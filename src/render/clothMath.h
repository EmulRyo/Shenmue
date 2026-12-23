#ifndef __CLOTHMATH_H__
#define __CLOTHMATH_H__

// The matrices and the angles of the simulation of the hair and the clothes (clothSim.h), as those of the game

#include <math.h>
#include <stdint.h>
#include <raylib.h>
#include <raymath.h>

#define CLOTHSIM_TURN       65536.0f    // Angles of the game: 0x10000 per turn

// Matrices: column vectors, a * b applies b first, as the matrix library of the game (which multiplies the current
// matrix on the right)

static inline Matrix Mul(Matrix a, Matrix b) {
    return MatrixMultiply(b, a);
}

static inline Vector3 Origin(Matrix m) {
    return (Vector3) { m.m12, m.m13, m.m14 };
}

static inline Vector3 Point(Matrix m, Vector3 v) {
    return Vector3Transform(v, m);
}

static inline float Radians(int32_t angle) {
    return (float)(int16_t)angle * (2.0f * PI / CLOTHSIM_TURN);
}

// Degrees to an angle of the game, as it converts them (deg * 8192 / 45, truncated)
static inline int32_t DegreesAngle(float degrees) {
    return (int32_t)(degrees * 8192.0f / 45.0f);
}

static inline float SinDegrees(float degrees) {
    return sinf(Radians(DegreesAngle(degrees)));
}

static inline Matrix RotX(int32_t a) { return MatrixRotateX(Radians(a)); }
static inline Matrix RotY(int32_t a) { return MatrixRotateY(Radians(a)); }
static inline Matrix RotZ(int32_t a) { return MatrixRotateZ(Radians(a)); }

// Rotation around X, then Y, then Z (0x0C091868)
static inline Matrix RotXYZ(const int32_t a[3]) {
    return Mul(Mul(RotZ(a[2]), RotY(a[1])), RotX(a[0]));
}

static inline Matrix Translate(Vector3 v) {
    return MatrixTranslate(v.x, v.y, v.z);
}

// Rotations given by their sine and cosine (0x0C1D4000, 0x0C1D4280)
static inline Matrix RotXSinCos(float s, float c) {
    Matrix m = MatrixIdentity();
    m.m5 = c; m.m6 = s; m.m9 = -s; m.m10 = c;
    return m;
}

static inline Matrix RotZSinCos(float s, float c) {
    Matrix m = MatrixIdentity();
    m.m0 = c; m.m1 = s; m.m4 = -s; m.m5 = c;
    return m;
}

static inline int32_t NodeAngle(float degrees) {
    return (int32_t)lroundf(degrees * CLOTHSIM_TURN / 360.0f);
}

static inline float Length(Vector3 v) {
    return sqrtf(v.x * v.x + v.y * v.y + v.z * v.z);
}

#endif
