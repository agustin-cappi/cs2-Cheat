#pragma once

#include <cmath>
#include <cstdint>

namespace math {

struct VEC2 {
    float x = 0.0f, y = 0.0f;
    VEC2() = default;
    VEC2(float xv, float yv) : x(xv), y(yv) {}
    VEC2 operator+(const VEC2& o) const { return {x + o.x, y + o.y}; }
    VEC2 operator-(const VEC2& o) const { return {x - o.x, y - o.y}; }
    VEC2 operator*(float s)      const { return {x * s, y * s}; }
    float length()    const { return std::sqrt(x * x + y * y); }
    float lengthSqr() const { return x * x + y * y; }
};

struct VEC3 {
    float x = 0.0f, y = 0.0f, z = 0.0f;
    VEC3() = default;
    VEC3(float xv, float yv, float zv) : x(xv), y(yv), z(zv) {}
    VEC3 operator+(const VEC3& o) const { return {x + o.x, y + o.y, z + o.z}; }
    VEC3 operator-(const VEC3& o) const { return {x - o.x, y - o.y, z - o.z}; }
    VEC3 operator*(float s)      const { return {x * s, y * s, z * s}; }
    float length()    const { return std::sqrt(x * x + y * y + z * z); }
    float lengthSqr() const { return x * x + y * y + z * z; }
    float dot(const VEC3& o) const { return x * o.x + y * o.y + z * o.z; }
};

struct VEC4 {
    float x = 0.0f, y = 0.0f, z = 0.0f, w = 0.0f;
};

// Row-major 4x4. Source2 ViewMatrix se interpreta así.
struct VMatrix {
    float m[4][4]{};
    inline const float* row(int r) const { return m[r]; }
};

// worldToScreen clásico Source2 — row-major, w-component del multiplicado por
// la row 3 decide visibilidad. Devuelve true si el punto está adelante.
inline bool worldToScreen(const VMatrix& mat, const VEC3& world,
                          float screenW, float screenH, VEC2& out) {
    const float* r0 = mat.row(0);
    const float* r1 = mat.row(1);
    const float* r3 = mat.row(3);

    const float w = r3[0] * world.x + r3[1] * world.y + r3[2] * world.z + r3[3];
    if (w < 0.01f) return false;

    const float cx = r0[0] * world.x + r0[1] * world.y + r0[2] * world.z + r0[3];
    const float cy = r1[0] * world.x + r1[1] * world.y + r1[2] * world.z + r1[3];

    const float ndcX = cx / w;
    const float ndcY = cy / w;

    out.x = screenW * 0.5f + ndcX * screenW * 0.5f;
    out.y = screenH * 0.5f - ndcY * screenH * 0.5f;
    return true;
}

inline float clamp(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }

} // namespace math
