#pragma once
#include <cstdint>
namespace strategikon::ui {
constexpr uint32_t rgb(uint32_t hex, uint32_t alpha = 255) { return alpha << 24 | (hex & 255) << 16 | (hex & 0xff00) | hex >> 16; }
constexpr uint32_t alpha(uint32_t c, float a) { return (c & 0xffffff) | uint32_t(float(c >> 24) * a) << 24; }
constexpr uint32_t mix(uint32_t a, uint32_t b, float k) { uint32_t o = 0; for (int i = 0; i < 32; i += 8) o |= uint32_t(float(a >> i & 255) * (1 - k) + float(b >> i & 255) * k + 0.5f) << i; return o; }
struct Rect { float x0, y0, x1, y1; bool has(float x, float y) const { return x >= x0 && x < x1 && y >= y0 && y < y1; } };
struct Pixel { float x = 0, y = 0; bool ok = false; };
}
