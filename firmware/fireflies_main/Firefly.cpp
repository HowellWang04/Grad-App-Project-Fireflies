/*
 *Firefly.cpp
 *萤火虫的移动、转向和亮度计算逻辑。
*/

#include "Firefly.h"
#include <Arduino.h>

static float quadraticCurve(float t) {
  float x = t - 0.5f;
  float v = -4.0f * x * x + 1.0f;
  return (v < 0.0f) ? 0.0f : v;
}

void fireflyInit(FireflyState& state, const FireflyConfig& cfg, float startPos, uint32_t nowMs) {
  state.pos           = startPos;
  state.dir           = (random(2) == 0) ? 1 : -1;
  state.nextDirChange = nowMs + random(cfg.dirChangeMin, cfg.dirChangeMax);
  state.phase         = random(0, 1000) / 1000.0f;
}

void fireflyUpdate(FireflyState& state, const FireflyConfig& cfg, float dt, uint32_t nowMs, uint16_t numLeds) {
  state.pos += state.dir * cfg.speedPerSec * dt;

  const float maxPos = (float)(numLeds - 1);
  if (state.pos >= maxPos) {
    state.pos = maxPos;
    state.dir = -1;
    state.nextDirChange = nowMs + random(cfg.dirChangeMin, cfg.dirChangeMax);
  } else if (state.pos <= 0.0f) {
    state.pos = 0.0f;
    state.dir = 1;
    state.nextDirChange = nowMs + random(cfg.dirChangeMin, cfg.dirChangeMax);
  }

  if (nowMs >= state.nextDirChange) {
    state.dir = -state.dir;
    state.nextDirChange = nowMs + random(cfg.dirChangeMin, cfg.dirChangeMax);
  }

  float cycleSec = (cfg.blinkOnMs + cfg.blinkOffMs) / 1000.0f;
  state.phase += dt / cycleSec;
  if (state.phase >= 1.0f) state.phase -= 1.0f;
}

uint8_t fireflyBrightness(const FireflyConfig& cfg, float phase) {
  float onFraction = (float)cfg.blinkOnMs / (cfg.blinkOnMs + cfg.blinkOffMs);
  if (phase >= onFraction) return 0;
  float t = phase / onFraction;
  return (uint8_t)(quadraticCurve(t) * cfg.maxBrightness);
}
