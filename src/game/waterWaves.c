#include <math.h>
#include <string.h>
#include "game/waterWaves.h"

#define WATERWAVES_PI       3.14159265358979f
#define WATERWAVES_FFT      16      // Points of the Fourier transforms (the grid without its last row and column)
#define WATERWAVES_EPSILON  1.1920929e-7f
#define WATERWAVES_SHINE    0.37f   // The light under which the offset color is black (0x0C1CAB68)

// The generator of random numbers of the game (0x0C1CFE80, from 1): 15 bits, then a float of [0, 1) (0x0C1CFEA0)
static float Random(uint32_t* seed) {
    *seed = *seed * 0x41C64E6Du + 0x3039u;
    return (float)((*seed >> 16) & 0x7FFF) * (1.0f / 32768.0f);
}

void WaterWaves_Init(WaterWaves* waves, const SCNMap_Water* water, const float* speeds) {
    memset(waves, 0, sizeof(*waves));
    waves->frame = INT32_MIN;
    // The amplitudes (0x0C1C9880 then 0x0C1C9930): 100 / distance^(b / 2), times a, never 0 but the first
    float exponent = water->waves[1] * 0.5f;
    for (int j = 0; j < WATERWAVES_COUNT; j++) {
        for (int i = j == 0 ? 1 : 0; i < WATERWAVES_COUNT; i++) {
            float distance = sqrtf((float)(i * i + j * j));
            float amplitude = 100.0f / powf(distance, exponent) * water->waves[0];
            if (amplitude > -WATERWAVES_EPSILON && amplitude < WATERWAVES_EPSILON)
                amplitude = WATERWAVES_EPSILON;
            waves->amplitude[j * WATERWAVES_COUNT + i] = amplitude;
        }
    }
    // The speeds (0x0C1C99B0) and the phases (0x0C1CA6E0)
    uint32_t seed = 1;
    for (int w = 0; w < WATERWAVES_COUNT * WATERWAVES_COUNT; w++) {
        for (int p = 0; p < 2; p++) {
            waves->speed[w][p] = speeds != NULL ? speeds[w * 2 + p] : water->speeds[p];
            waves->phase[w][p] = Random(&seed) * (2.0f * WATERWAVES_PI);
        }
    }
}

// The cosine and the sine of an angle as the SH-4 gives them (fsca), of the angle in 1/65536 of a turn
static void CosSin(float angle, float* cosine, float* sine) {
    int32_t units = (int32_t)(angle * (65536.0f / (2.0f * WATERWAVES_PI)));
    double turn = (double)(units & 0xFFFF) * (2.0 * 3.14159265358979323846 / 65536.0);
    *cosine = (float)cos(turn);
    *sine = (float)sin(turn);
}

// The 16 points from first, every step, transformed (0x0C1DF0B0: e^-i, divided by 16)
static void Transform(float* real, float* imaginary, int first, int step) {
    static float s_cos[WATERWAVES_FFT], s_sin[WATERWAVES_FFT];
    if (s_cos[0] == 0.0f) {
        for (int k = 0; k < WATERWAVES_FFT; k++) {
            s_cos[k] = (float)cos(2.0 * 3.14159265358979323846 * k / WATERWAVES_FFT);
            s_sin[k] = (float)sin(2.0 * 3.14159265358979323846 * k / WATERWAVES_FFT);
        }
    }
    float inReal[WATERWAVES_FFT], inImaginary[WATERWAVES_FFT];
    for (int n = 0; n < WATERWAVES_FFT; n++) {
        inReal[n] = real[first + n * step];
        inImaginary[n] = imaginary[first + n * step];
    }
    for (int k = 0; k < WATERWAVES_FFT; k++) {
        float sumReal = 0.0f, sumImaginary = 0.0f;
        for (int n = 0; n < WATERWAVES_FFT; n++) {
            int t = (n * k) % WATERWAVES_FFT;
            sumReal += inReal[n] * s_cos[t] + inImaginary[n] * s_sin[t];
            sumImaginary += inImaginary[n] * s_cos[t] - inReal[n] * s_sin[t];
        }
        real[first + k * step] = sumReal * (1.0f / WATERWAVES_FFT);
        imaginary[first + k * step] = sumImaginary * (1.0f / WATERWAVES_FFT);
    }
}

// The heights at a frame from those of the frame before (0x0C1CA500): the spectrum leaves the middle row and column
// (8) as they were, so they keep the heights of the frame before
static void Step(WaterWaves* waves, int32_t frame) {
    float* re = waves->real;
    float* im = waves->imaginary;
    const int side = WATERWAVES_SIDE, last = WATERWAVES_SIDE - 1;
    // The spectrum (0x0C1DF490): each wave and its mirror, the first phase at (j, i), the second at (j, 16 - i)
    for (int j = 0; j < WATERWAVES_COUNT; j++) {
        for (int i = 0; i < WATERWAVES_COUNT; i++) {
            int w = j * WATERWAVES_COUNT + i;
            float c[2], s[2], amplitude = waves->amplitude[w];
            for (int p = 0; p < 2; p++) {
                // Advanced by its speed every frame and kept within -pi and pi
                double phase = (double)waves->phase[w][p] + (double)frame * waves->speed[w][p];
                phase -= 2.0 * 3.14159265358979323846 * floor((phase + 3.14159265358979323846) / (2.0 * 3.14159265358979323846));
                CosSin((float)phase, &c[p], &s[p]);
            }
            re[j * side + i] = amplitude * c[0];
            im[j * side + i] = amplitude * s[0];
            re[(last - j) * side + last - i] = amplitude * c[0];
            im[(last - j) * side + last - i] = -amplitude * s[0];
            re[j * side + last - i] = amplitude * c[1];
            im[j * side + last - i] = amplitude * s[1];
            re[(last - j) * side + i] = amplitude * c[1];
            im[(last - j) * side + i] = -amplitude * s[1];
        }
    }
    const int corners[4] = { 0, last, last * side, last * side + last };
    for (int k = 0; k < 4; k++)
        re[corners[k]] = im[corners[k]] = 0.0f;
    for (int r = 0; r < WATERWAVES_FFT; r++)
        Transform(re, im, r * side, 1);
    for (int c = 0; c < WATERWAVES_FFT; c++)
        Transform(re, im, c, side);
    // The last column and row repeat the first ones
    for (int r = 0; r < side; r++) {
        re[r * side + last] = re[r * side];
        im[r * side + last] = im[r * side];
    }
    for (int c = 0; c < side; c++) {
        re[last * side + c] = re[c];
        im[last * side + c] = im[c];
    }
    waves->frame = frame;
}

// Of two vectors
static void Cross(const float a[3], const float b[3], float out[3]) {
    out[0] = a[1] * b[2] - a[2] * b[1];
    out[1] = a[2] * b[0] - a[0] * b[2];
    out[2] = a[0] * b[1] - a[1] * b[0];
}

const float* WaterWaves_Heights(WaterWaves* waves, int32_t frame) {
    // From the frame before, else from nothing at the frame before it
    if (waves->frame != frame) {
        if (frame == INT32_MIN || waves->frame != frame - 1) {
            memset(waves->real, 0, sizeof(waves->real));
            memset(waves->imaginary, 0, sizeof(waves->imaginary));
            if (frame != INT32_MIN)
                Step(waves, frame - 1);
        }
        Step(waves, frame);
    }
    return waves->real;
}

float WaterWaves_HeightAt(const float* heights, const SCNMap_Water* water, float x, float z) {
    if (!(water->scale > 0.0f))
        return 0.0f;
    // In the tile that holds the point, the tiles spaced from the one at the position
    float along[2] = { x, z };
    float index[2];
    for (int a = 0; a < 2; a++) {
        float spacing = water->spacing[a] > 0.0f ? water->spacing[a] : 16.0f;
        along[a] -= roundf(along[a] / spacing) * spacing;
        // The row (along X) or the column (along Z): 8 at the center, 0 at 8 scale
        index[a] = 8.0f - along[a] / water->scale;
        index[a] = index[a] < 0.0f ? 0.0f : index[a] > (float)(WATERWAVES_SIDE - 1) ? (float)(WATERWAVES_SIDE - 1) : index[a];
    }
    int r = (int)index[0], c = (int)index[1];
    r = r > WATERWAVES_SIDE - 2 ? WATERWAVES_SIDE - 2 : r;
    c = c > WATERWAVES_SIDE - 2 ? WATERWAVES_SIDE - 2 : c;
    float fr = index[0] - (float)r, fc = index[1] - (float)c;
    const float* h = heights + r * WATERWAVES_SIDE + c;
    return (h[0] * (1.0f - fc) + h[1] * fc) * (1.0f - fr) +
        (h[WATERWAVES_SIDE] * (1.0f - fc) + h[WATERWAVES_SIDE + 1] * fc) * fr;
}

void WaterWaves_Compute(WaterWaves* waves, const SCNMap_Water* water, int32_t frame, const float ambient[3],
    WaterWaves_Grid* grid) {
    const float* height = WaterWaves_Heights(waves, frame);
    memcpy(grid->height, height, sizeof(grid->height));
    // The light, turned into the frame of the tiles (0x0C1D4540): the one of the surface, toward it
    float light[3] = { 0.0f, 1.0f, 0.0f };
    if (water->lit) {
        float length = sqrtf(water->light[0] * water->light[0] + water->light[1] * water->light[1] +
            water->light[2] * water->light[2]);
        float turn = (float)water->angle * (2.0f * WATERWAVES_PI / 65536.0f), c = cosf(turn), s = sinf(turn);
        float x = length > 0.0f ? -water->light[0] / length : 0.0f, z = length > 0.0f ? -water->light[2] / length : 0.0f;
        light[0] = x * c - z * s;
        light[1] = length > 0.0f ? -water->light[1] / length : 1.0f;
        light[2] = x * s + z * c;
    }
    // The type of lighting (0x0C18B044): 1 the color lit over the luminance of the ambient color, with a shine; 2 the
    // color darkened by that luminance, lit over 0.3, with a shine; else the color lit over the luminance
    float luminance = ambient != NULL ? 0.3f * ambient[0] + 0.59f * ambient[1] + 0.11f * ambient[2] : 1.0f;
    int mode = (water->lighting & SCNMAP_WATER_LIGHTING_1) ? 1 : (water->lighting & SCNMAP_WATER_LIGHTING_2) ? 2 : 0;
    int rgb[3] = { water->color[1], water->color[2], water->color[3] };
    float base = luminance;
    if (mode == 2) {
        for (int k = 0; k < 3; k++)
            rgb[k] = (int)((float)rgb[k] * luminance);
        base = 0.3f;
    }
    // Each point (0x0C1CA7F0) by the normal of the triangle of the grid toward the next row and the next column (the
    // last row toward the row before; the next column of the last one is the first of the next row, as the game reads
    // it)
    const int side = WATERWAVES_SIDE;
    const float scale = water->scale;
    grid->hasOffset = false;
    for (int r = 0; r < side; r++) {
        for (int col = 0; col < side; col++) {
            float normal[3];
            if (r == 0) {
                float h0 = height[col], h1 = height[side + col], h2 = height[col + 1];
                float e1[3] = { scale, h1 - h0, 0.0f }, e2[3] = { 0.0f, h2 - h0, scale };
                Cross(e2, e1, normal);
            } else {
                int before = (r - 1) * side + col;
                float h0 = height[before], h1 = height[before + side], h2 = height[before + 1];
                float a[3] = { -scale, h0 - h1, 0.0f }, b[3] = { -scale, h2 - h1, scale };
                Cross(a, b, normal);
            }
            float length = sqrtf(normal[0] * normal[0] + normal[1] * normal[1] + normal[2] * normal[2]);
            float lit = length > 0.0f ? (normal[0] * light[0] + normal[1] * light[1] + normal[2] * light[2]) / length : 0.0f;
            lit += base;
            float factor = lit > 1.0f ? 1.0f : lit < 0.0f ? 0.0f : lit;
            float shine = 0.0f;
            if (mode != 0 && !(WATERWAVES_SHINE > lit)) {
                shine = powf(lit, 16.0f);
                shine = shine > 1.0f ? 1.0f : shine;
            }
            int point = r * side + col;
            for (int k = 0; k < 3; k++) {
                grid->color[point][k] = (uint8_t)(int)((float)rgb[k] * factor);
                grid->offset[point][k] = (uint8_t)(int)((float)rgb[k] * shine);
                grid->hasOffset |= grid->offset[point][k] != 0;
            }
        }
    }
}
