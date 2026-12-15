#include "sigmadrift.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>

#ifndef M_PI_F
#define M_PI_F 3.14159265358979323846f
#endif

namespace aimbot::sigmadrift {

namespace {

constexpr std::uint32_t kSeed = 0xDEADBEEFu;
std::uint32_t g_rng = kSeed;

inline std::uint32_t xorshift32() {
    std::uint32_t s = g_rng;
    s ^= s << 13;
    s ^= s >> 17;
    s ^= s << 5;
    g_rng = s;
    return s;
}

inline float randFloat() {
    const std::uint32_t s = xorshift32();
    return static_cast<float>(s & 0xFFFFu) / 32767.5f - 1.0f;
}

inline float randUniform() {
    const std::uint32_t s = xorshift32();
    return static_cast<float>(s & 0xFFFFu) / 65535.0f;
}

bool  g_normalHasSpare = false;
float g_normalSpare    = 0.0f;

float randNormal() {
    if (g_normalHasSpare) {
        g_normalHasSpare = false;
        return g_normalSpare;
    }
    float u, v, s;
    do {
        u = randFloat();
        v = randFloat();
        s = u * u + v * v;
    } while (s >= 1.0f || s < 1.0e-6f);
    const float mul = std::sqrt(-2.0f * std::log(s) / s);
    g_normalSpare    = v * mul;
    g_normalHasSpare = true;
    return u * mul;
}

constexpr float kOuTheta     = 3.5f;
constexpr float kOuSigma     = 1.2f;

constexpr float kTremorFreqMin = 8.0f;
constexpr float kTremorFreqMax = 12.0f;
constexpr float kTremorAmpMin  = 0.15f;
constexpr float kTremorAmpMax  = 0.55f;

constexpr float kSdnK          = 0.04f;

constexpr float kProximityMaxMove = 20.0f;
constexpr float kDtMin = 0.001f, kDtMax = 0.1f;
constexpr int   kHidMax = 127;

float g_ou_x = 0.0f, g_ou_y = 0.0f;

bool  g_tremorInit = false;
float g_tremorFreq    = 10.0f;
float g_tremorAmp     = 0.3f;
float g_tremorPhaseX  = 0.0f;
float g_tremorPhaseY  = 0.0f;
float g_tremorElapsed = 0.0f;

float g_accumX = 0.0f, g_accumY = 0.0f;

void randomizeTremor() {
    g_tremorFreq    = kTremorFreqMin + randUniform() * (kTremorFreqMax - kTremorFreqMin);
    g_tremorAmp     = kTremorAmpMin  + randUniform() * (kTremorAmpMax  - kTremorAmpMin);
    g_tremorPhaseX  = randUniform() * 2.0f * M_PI_F;
    g_tremorPhaseY  = randUniform() * 2.0f * M_PI_F;
    g_tremorElapsed = 0.0f;
    g_tremorInit    = true;
}

} // namespace

void reset() {
    g_ou_x = 0.0f;
    g_ou_y = 0.0f;
    g_accumX = 0.0f;
    g_accumY = 0.0f;
    g_normalHasSpare = false;
    g_normalSpare    = 0.0f;
    randomizeTremor();
}

bool step(float mx, float my, float dt, int& outDx, int& outDy) {
    if (!g_tremorInit) randomizeTremor();

    dt = std::clamp(dt, kDtMin, kDtMax);
    const float sqrtDt = std::sqrt(dt);

    const float baseMag = std::sqrt(mx * mx + my * my);
    const float speed   = baseMag / (dt * 1000.0f);

    g_ou_x += -kOuTheta * g_ou_x * dt + kOuSigma * sqrtDt * randNormal();
    g_ou_y += -kOuTheta * g_ou_y * dt + kOuSigma * sqrtDt * randNormal();

    g_tremorElapsed += dt;
    const float tremorGain = 1.0f / (1.0f + speed * 0.3f);
    const float omega      = 2.0f * M_PI_F * g_tremorFreq * g_tremorElapsed;
    const float trX = g_tremorAmp * tremorGain * std::sin(omega + g_tremorPhaseX);
    const float trY = g_tremorAmp * tremorGain * std::sin(omega + g_tremorPhaseY);

    const float sdnX = kSdnK * speed * randNormal();
    const float sdnY = kSdnK * speed * randNormal();

    const float proximity = std::min(baseMag / kProximityMaxMove, 1.0f);
    mx += (g_ou_x + trX + sdnX) * proximity;
    my += (g_ou_y + trY + sdnY) * proximity;

    mx += g_accumX;
    my += g_accumY;

    const float rx = std::round(mx);
    const float ry = std::round(my);

    g_accumX = mx - rx;
    g_accumY = my - ry;

    const int ix = std::clamp(static_cast<int>(rx), -kHidMax, kHidMax);
    const int iy = std::clamp(static_cast<int>(ry), -kHidMax, kHidMax);

    outDx = ix;
    outDy = iy;

    return ix != 0 || iy != 0;
}

} // namespace aimbot::sigmadrift
