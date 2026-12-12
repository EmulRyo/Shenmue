#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "audio/audioLimiter.h"

#define LIMITER_PI          3.14159265358979323846
#define LIMITER_WINDOW      4096        // Longest window
#define LIMITER_BANDS       25
#define LIMITER_LOUDNESS    1000.0f     // The default parameters of the effect
#define LIMITER_RELEASE     6.0
#define LIMITER_MAX_GAIN    20.0f
// What a band adds to the next one and to the one after it
#define LIMITER_SPREAD1     0.0316
#define LIMITER_SPREAD2     0.000316

// End of each critical band of the ear in Hz, and the power under which nothing is heard in it
static const uint32_t BAND_END[LIMITER_BANDS] = {
    100, 200, 300, 400, 510, 630, 770, 920, 1080, 1270, 1480, 1720, 2000, 2320, 2700, 3150, 3700, 4400, 5300, 6400,
    7700, 9500, 12000, 15500, 22000
};
static const float BAND_THRESHOLD[LIMITER_BANDS] = {
    1000.0f, 100.0f, 31.6f, 10.0f, 3.16f, 2.0f, 1.0f, 1.0f, 0.316f, 0.316f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f,
    1.0f, 1.0f, 1.0f, 1.0f, 4.0f, 10.0f, 100.0f, 1000.0f
};

struct AudioLimiter {
    uint32_t    window;                         // A power of 2, of two blocks
    uint32_t    bands[LIMITER_BANDS + 1];       // First bin of each band
    float       weights[LIMITER_WINDOW];        // Hann window, to the scale of 16 bits
    float       cosines[LIMITER_WINDOW / 2];
    float       sines[LIMITER_WINDOW / 2];
    float       release;                        // Most that the gain grows in a block
    float       gain;
    uint32_t    filled;                         // Frames of the current block
    float       previous[LIMITER_WINDOW];       // Stereo blocks: the one before the current one, not played yet
    float       current[LIMITER_WINDOW];
    float       output[LIMITER_WINDOW];
    float       real[LIMITER_WINDOW], imaginary[LIMITER_WINDOW];
};

AudioLimiter* AudioLimiter_Create(uint32_t rate) {
    AudioLimiter* limiter = calloc(1, sizeof(AudioLimiter));
    if (limiter == NULL)
        return NULL;
    // The first power of 2 from 10 ms, twice
    uint32_t block = 1;
    while (block < rate / 100 && block < LIMITER_WINDOW / 2)
        block *= 2;
    uint32_t window = block * 2;
    limiter->window = window;
    for (uint32_t i = 0; i < LIMITER_BANDS; i++) {
        uint32_t end = (uint32_t)((float)BAND_END[i] * window / rate + 1.0f);
        if (end <= limiter->bands[i])
            end = limiter->bands[i] + 1;
        limiter->bands[i + 1] = end < block ? end : block;
    }
    for (uint32_t i = 0; i < window; i++)
        limiter->weights[i] = (float)((0.5 - 0.5 * cos((i + 0.5) / window * 2.0 * LIMITER_PI)) / block * 32768.0);
    for (uint32_t i = 0; i < block; i++) {
        limiter->cosines[i] = (float)cos(2.0 * LIMITER_PI * i / window);
        limiter->sines[i] = (float)-sin(2.0 * LIMITER_PI * i / window);
    }
    limiter->release = (float)pow(10.0, (double)block / rate * LIMITER_RELEASE / 4.0 * 5.0);
    limiter->gain = 1.0f;
    return limiter;
}

void AudioLimiter_Destroy(AudioLimiter* limiter) {
    free(limiter);
}

// Fourier transform in place, in real and imaginary
static void Transform(AudioLimiter* limiter) {
    uint32_t count = limiter->window;
    float* real = limiter->real;
    float* imaginary = limiter->imaginary;
    for (uint32_t i = 1, j = 0; i < count; i++) {
        uint32_t bit = count / 2;
        for (; j & bit; bit /= 2)
            j ^= bit;
        j ^= bit;
        if (i < j) {
            float value = real[i];
            real[i] = real[j];
            real[j] = value;
            value = imaginary[i];
            imaginary[i] = imaginary[j];
            imaginary[j] = value;
        }
    }
    for (uint32_t half = 1; half < count; half *= 2) {
        uint32_t step = count / 2 / half;
        for (uint32_t start = 0; start < count; start += half * 2) {
            for (uint32_t i = 0; i < half; i++) {
                uint32_t a = start + i, b = a + half;
                float c = limiter->cosines[i * step], s = limiter->sines[i * step];
                float x = real[b] * c - imaginary[b] * s, y = real[b] * s + imaginary[b] * c;
                real[b] = real[a] - x;
                imaginary[b] = imaginary[a] - y;
                real[a] += x;
                imaginary[a] += y;
            }
        }
    }
}

// How loud the previous and the current blocks are heard, with both channels
static float Loudness(AudioLimiter* limiter) {
    uint32_t window = limiter->window, block = window / 2;
    for (uint32_t i = 0; i < window; i++) {
        const float* frame = i < block ? &limiter->previous[i * 2] : &limiter->current[(i - block) * 2];
        limiter->real[i] = frame[0] * limiter->weights[i];
        limiter->imaginary[i] = frame[1] * limiter->weights[i];
    }
    // Both channels with one transform, one as the real part and the other as the imaginary one
    Transform(limiter);
    float bands[LIMITER_BANDS] = { 0 };
    for (int channel = 0; channel < 2; channel++) {
        float sign = channel == 0 ? 1.0f : -1.0f;
        for (int band = 0; band < LIMITER_BANDS; band++) {
            for (uint32_t i = limiter->bands[band]; i < limiter->bands[band + 1]; i++) {
                uint32_t mirror = (window - i) % window;
                float x = (limiter->real[i] + sign * limiter->real[mirror]) * 0.5f;
                float y = (limiter->imaginary[i] - sign * limiter->imaginary[mirror]) * 0.5f;
                bands[band] += x * x + y * y;
            }
            bands[band] = bands[band] > BAND_THRESHOLD[band] ? bands[band] - BAND_THRESHOLD[band] : 0.0f;
        }
    }
    // The lowest bands have few bins: each one adds to the next ones
    for (int band = 4; band >= 2; band--)
        bands[band] += bands[band - 1] * 0.5f + bands[band - 2] * 0.25f;
    for (int band = LIMITER_BANDS - 1; band >= 2; band--)
        bands[band] = (float)(bands[band] + bands[band - 1] * LIMITER_SPREAD1 + bands[band - 2] * LIMITER_SPREAD2);
    bands[1] = (float)(bands[1] + bands[0] * LIMITER_SPREAD1);
    float loudness = 0.0f;
    for (int band = 0; band < LIMITER_BANDS; band++)
        loudness += sqrtf(sqrtf(bands[band]));
    return loudness * 1.72f;
}

// Plays the previous block, going from its gain to the one of the window of both blocks
static void ProcessBlock(AudioLimiter* limiter) {
    uint32_t block = limiter->window / 2;
    float gain = sqrtf(powf(LIMITER_LOUDNESS / (Loudness(limiter) + 10.0f), 1.75f));
    gain = fminf(gain, LIMITER_MAX_GAIN);
    float highest = limiter->gain * limiter->release;
    gain = fminf(gain, highest == 0.0f ? 0.01f : highest);
    float peak = 0.0f;
    for (uint32_t i = 0; i < block * 2; i++)
        peak = fmaxf(peak, fmaxf(fabsf(limiter->previous[i]), fabsf(limiter->current[i])));
    if (peak >= 0.01f)
        gain = fminf(gain, 1.0f / peak);
    for (uint32_t i = 0; i < block; i++) {
        float level = limiter->gain + (gain - limiter->gain) * i / block;
        limiter->output[i * 2] = limiter->previous[i * 2] * level;
        limiter->output[i * 2 + 1] = limiter->previous[i * 2 + 1] * level;
    }
    limiter->gain = gain;
    memcpy(limiter->previous, limiter->current, block * 2 * sizeof(float));
}

void AudioLimiter_Process(AudioLimiter* limiter, float* samples, uint32_t frames) {
    for (uint32_t i = 0; i < frames; i++) {
        float* frame = &samples[i * 2];
        float* input = &limiter->current[limiter->filled * 2];
        const float* output = &limiter->output[limiter->filled * 2];
        input[0] = frame[0];
        input[1] = frame[1];
        frame[0] = output[0];
        frame[1] = output[1];
        if (++limiter->filled == limiter->window / 2) {
            ProcessBlock(limiter);
            limiter->filled = 0;
        }
    }
}
