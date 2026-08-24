/*
 *FireflySwarm.cpp
 *萤火虫群体的批量初始化和同步逻辑。
*/

#include "FireflySwarm.h"
#include <Arduino.h>

void swarmInit(SwarmState& swarm, const SwarmConfig& cfg, uint16_t numLeds, uint32_t nowMs) {
  for (uint8_t i = 0; i < cfg.count; i++) {
    fireflyInit(swarm.flies[i], cfg.firefly, random(0, numLeds), nowMs);
    swarm.flies[i].phaseDrift = cfg.count > 1
      ? -1.0f + 2.0f * i / (cfg.count - 1)
      : 0.0f;
  }
}

void swarmUpdate(SwarmState& swarm, const SwarmConfig& cfg, float dt, uint32_t nowMs, uint16_t numLeds) {
  for (uint8_t i = 0; i < cfg.count; i++) {
    fireflyUpdate(swarm.flies[i], cfg.firefly, dt, nowMs, numLeds);
    swarm.flies[i].phase +=
      cfg.phaseDisruptionPerSec * swarm.flies[i].phaseDrift * dt;
    swarm.flies[i].phase -= floorf(swarm.flies[i].phase);
  }

  for (uint8_t i = 0; i < cfg.count; i++) {
    float pull = 0.0f;
    for (uint8_t j = 0; j < cfg.count; j++) {
      if (j == i) continue;
      float diff = swarm.flies[j].phase - swarm.flies[i].phase;
      pull += sinf(diff * TWO_PI);
    }
    swarm.flies[i].phase += cfg.couplingStrength * dt * pull / cfg.count;
    swarm.flies[i].phase -= floorf(swarm.flies[i].phase);
  }
}
