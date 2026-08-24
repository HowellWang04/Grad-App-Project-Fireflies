/*
 *FireflySwarm.h
 *萤火虫群体的数据结构和函数声明。
*/

#pragma once
#include "Firefly.h"

#define MAX_FIREFLIES 35

struct SwarmConfig {
  uint8_t       count;
  float         couplingStrength;
  float         phaseDisruptionPerSec;
  FireflyConfig firefly;
};

struct SwarmState {
  FireflyState flies[MAX_FIREFLIES];
};

void swarmInit(SwarmState& swarm, const SwarmConfig& cfg, uint16_t numLeds, uint32_t nowMs);
void swarmUpdate(SwarmState& swarm, const SwarmConfig& cfg, float dt, uint32_t nowMs, uint16_t numLeds);
