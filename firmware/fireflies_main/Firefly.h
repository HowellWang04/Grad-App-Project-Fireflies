/*
 *Firefly.h
 *萤火虫的数据结构定义和函数声明。
*/

#pragma once
#include <stdint.h>

struct FireflyConfig {
  uint8_t  hue;
  uint8_t  saturation;
  uint8_t  maxBrightness;
  uint32_t blinkOnMs;
  uint32_t blinkOffMs;
  float    speedPerSec;
  uint32_t dirChangeMin;
  uint32_t dirChangeMax;
};

struct FireflyState {
  float    pos;
  int8_t   dir;
  uint32_t nextDirChange;
  float    phase;
  float    phaseDrift;
};

void fireflyInit(FireflyState& state, const FireflyConfig& cfg, float startPos, uint32_t nowMs);
void fireflyUpdate(FireflyState& state, const FireflyConfig& cfg, float dt, uint32_t nowMs, uint16_t numLeds);
uint8_t fireflyBrightness(const FireflyConfig& cfg, float phase);
