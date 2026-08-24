/*
  fireflies_main.ino
  Fireflies 正式版主固件起点。

  合并内容:
    - firefly_swarm: WS2812B 萤火虫群体动画
    - ld2410b_test: LD2410B 运动/静止/距离解析
    - comm_test: 光敏输入和可选 UDP 调试输出
    - Unity UI: 只控制两个互动 swarm 的同步开始/结束

  接线:
    Swarm 1 WS2812B DIN -> ESP32 GPIO14 (60 LEDs, 左侧互动区)
    Swarm 2 WS2812B DIN -> ESP32 GPIO13 (60 LEDs, 右侧互动区)
    Swarm 3 WS2812B DIN -> ESP32 GPIO27 (300 LEDs)
    Light 1 SIG      -> ESP32 GPIO34 (ADC1)
    Light 2 SIG      -> ESP32 GPIO35 (ADC1)
    Radar 1 TX       -> ESP32 GPIO32
    Radar 1 RX       -> ESP32 GPIO33
    Radar 2 TX       -> ESP32 GPIO25
    Radar 2 RX       -> ESP32 GPIO26
    共地             -> ESP32 GND
*/

#include <FastLED.h>
#include <WiFi.h>
#include <WiFiUdp.h>
#include "FireflySwarm.h"

// ===== 功能开关 =====
#define ENABLE_WIFI_UDP 1 // 需要 Unity 控制同步时改为 1，并填写 WiFi 名称和密码

// ===== 引脚 =====
#define SWARM1_DATA_PIN 14
#define SWARM2_DATA_PIN 13
#define SWARM3_DATA_PIN 27
#define LIGHT1_PIN    34
#define LIGHT2_PIN    35
#define RADAR1_RX_PIN 32
#define RADAR1_TX_PIN 33
#define RADAR2_RX_PIN 25
#define RADAR2_TX_PIN 26
#define ONBOARD_LED  2

// ===== 灯带 =====
#define SWARM1_LED_COUNT 60
#define SWARM2_LED_COUNT 60
#define SWARM3_LED_COUNT 300
#define LED_TYPE    WS2812B
#define COLOR_ORDER GRB

// ===== LD2410B =====
#define RADAR_BAUD 256000
static const uint8_t RADAR_FRAME_HEADER[] = {0xF4, 0xF3, 0xF2, 0xF1};
static const uint8_t RADAR_FRAME_TAIL[]   = {0xF8, 0xF7, 0xF6, 0xF5};

// ===== 可调阈值 =====
static const uint16_t RADAR_NEAR_CM = 120;
static const uint16_t RADAR_FAR_CM = 220;
static const uint8_t RADAR_MIN_MOVING_ENERGY = 45;
static const uint16_t LIGHT_STRONG_THRESHOLD = 1400;
static const uint16_t LIGHT_MAX_THRESHOLD = 3000;
static const float DISTURBANCE_RISE_RATE = 1.2f;
static const float DISTURBANCE_RECOVERY_RATE = 1.2f;
static const float MAX_FIREFLIES_REMOVED = 4.0f;
static const float MAX_SPEED_INCREASE = 4.5f;
static const float MAX_BRIGHTNESS_REDUCTION = 0.90f;
static const float MAX_COUPLING_REDUCTION = 0.90f;
static const float MAX_PHASE_DISRUPTION_PER_SEC = 0.70f;
static const float SYNC_TRANSITION_RATE = 1.0f;
static const float DISTURBANCE_EFFECT_EXPONENT = 0.70f;

// ===== UDP 调试，可按需打开 ENABLE_WIFI_UDP =====
const char* WIFI_SSID = "YOUR_WIFI_NAME";
const char* WIFI_PASS = "YOUR_WIFI_PASSWORD";
const uint16_t TELEMETRY_PORT = 4212;
const uint16_t COMMAND_PORT = 4211;
IPAddress broadcastIP(255, 255, 255, 255);
WiFiUDP telemetryUdp;
WiFiUDP commandUdp;
IPAddress lastUnityIP(0, 0, 0, 0);
bool hasUnityClient = false;
bool commandUdpStarted = false;
uint32_t lastWifiAttemptMs = 0;

CRGB swarm1Leds[SWARM1_LED_COUNT];
CRGB swarm2Leds[SWARM2_LED_COUNT];
CRGB swarm3Leds[SWARM3_LED_COUNT];
CRGB* swarmLedBuffers[3] = {swarm1Leds, swarm2Leds, swarm3Leds};

static const uint8_t SWARM_COUNT = 3;
static const uint8_t INTERACTIVE_SWARM_COUNT = 2;
static const uint16_t SWARM_LED_COUNTS[SWARM_COUNT] = {
  SWARM1_LED_COUNT,
  SWARM2_LED_COUNT,
  SWARM3_LED_COUNT
};
static const uint8_t SWARM_FIREFLY_COUNTS[SWARM_COUNT] = {8, 8, 35};
static const float SYNC_OFF = 0.0f;
static const float SYNC_ON = 0.5f;

static const SwarmConfig baseCfg = {
  .count            = 8,
  .couplingStrength = 0.0f,
  .phaseDisruptionPerSec = 0.0f,
  .firefly = {
    .hue           = 72,
    .saturation    = 190,
    .maxBrightness = 240,
    .blinkOnMs     = 700,
    .blinkOffMs    = 1400,
    .speedPerSec   = 1.5f,
    .dirChangeMin  = 3500,
    .dirChangeMax  = 7000,
  }
};

struct RadarReport {
  uint8_t targetState;
  uint16_t movingDistance;
  uint8_t movingEnergy;
  uint16_t stillDistance;
  uint8_t stillEnergy;
  uint16_t detectDistance;
  uint32_t updatedAt;
};

SwarmState swarms[SWARM_COUNT];
static const uint8_t RADAR_COUNT = 2;
RadarReport radars[RADAR_COUNT] = {};
HardwareSerial radar2Serial(1);

struct RadarParserState {
  uint8_t frameBuf[128];
  uint8_t frameLen;
  uint8_t headerMatch;
  bool collecting;
  uint32_t lastByteMs;
};

RadarParserState radarParsers[RADAR_COUNT] = {};
uint32_t lastFrameTime = 0;
uint32_t lastTelemetryMs = 0;
float disturbances[INTERACTIVE_SWARM_COUNT] = {0.0f, 0.0f};
int lightValues[2] = {0, 0};
float syncTarget[SWARM_COUNT] = {SYNC_OFF, SYNC_OFF, SYNC_OFF};
float syncCurrent[SWARM_COUNT] = {0.0f, 0.0f, 0.0f};

enum LightOverrideMode {
  LIGHT_AUTO,
  LIGHT_FORCE_ON,
  LIGHT_FORCE_OFF
};

LightOverrideMode lightOverrideModes[INTERACTIVE_SWARM_COUNT] = {LIGHT_AUTO, LIGHT_AUTO};

enum DisturbanceOverrideMode {
  DISTURBANCE_AUTO,
  DISTURBANCE_FORCE_ZERO
};

DisturbanceOverrideMode disturbanceOverrideModes[INTERACTIVE_SWARM_COUNT] = {
  DISTURBANCE_AUTO,
  DISTURBANCE_AUTO
};

static bool frameEndsWith(const RadarParserState& parser, const uint8_t* pattern, uint8_t len) {
  if (parser.frameLen < len) return false;

  for (uint8_t i = 0; i < len; i++) {
    if (parser.frameBuf[parser.frameLen - len + i] != pattern[i]) return false;
  }
  return true;
}

static uint16_t readU16LE(const uint8_t* buffer, uint8_t lowIndex) {
  return (uint16_t)buffer[lowIndex] | ((uint16_t)buffer[lowIndex + 1] << 8);
}

static const char* radarTargetName(uint8_t state) {
  switch (state) {
    case 0: return "NONE";
    case 1: return "MOVING";
    case 2: return "STILL";
    case 3: return "BOTH";
    default: return "UNKNOWN";
  }
}

static void parseRadarFrame(uint8_t radarIndex) {
  RadarParserState& parser = radarParsers[radarIndex];
  RadarReport& report = radars[radarIndex];
  if (parser.frameLen < 23) return;
  if (parser.frameBuf[6] != 0x02 || parser.frameBuf[7] != 0xAA) return;

  report.targetState = parser.frameBuf[8];
  report.movingDistance = readU16LE(parser.frameBuf, 9);
  report.movingEnergy = parser.frameBuf[11];
  report.stillDistance = readU16LE(parser.frameBuf, 12);
  report.stillEnergy = parser.frameBuf[14];
  report.detectDistance = readU16LE(parser.frameBuf, 15);
  report.updatedAt = millis();
}

static void updateRadarPort(HardwareSerial& serial, uint8_t radarIndex) {
  RadarParserState& parser = radarParsers[radarIndex];

  while (serial.available() > 0) {
    uint8_t b = serial.read();
    parser.lastByteMs = millis();

    if (!parser.collecting) {
      if (b == RADAR_FRAME_HEADER[parser.headerMatch]) {
        parser.frameBuf[parser.headerMatch++] = b;
        if (parser.headerMatch == sizeof(RADAR_FRAME_HEADER)) {
          parser.collecting = true;
          parser.frameLen = sizeof(RADAR_FRAME_HEADER);
          parser.headerMatch = 0;
        }
      } else {
        parser.headerMatch = (b == RADAR_FRAME_HEADER[0]) ? 1 : 0;
        if (parser.headerMatch == 1) parser.frameBuf[0] = b;
      }
    } else {
      if (parser.frameLen < sizeof(parser.frameBuf)) {
        parser.frameBuf[parser.frameLen++] = b;
      } else {
        parser.collecting = false;
        parser.frameLen = 0;
        parser.headerMatch = 0;
        return;
      }

      if (frameEndsWith(parser, RADAR_FRAME_TAIL, sizeof(RADAR_FRAME_TAIL))) {
        parseRadarFrame(radarIndex);
        parser.collecting = false;
        parser.frameLen = 0;
        parser.headerMatch = 0;
      }
    }
  }

  if (parser.collecting && millis() - parser.lastByteMs > 100) {
    parser.collecting = false;
    parser.frameLen = 0;
    parser.headerMatch = 0;
  }
}

static void updateRadars() {
  updateRadarPort(Serial2, 0);
  updateRadarPort(radar2Serial, 1);
}

static float clamp01(float v) {
  if (v < 0.0f) return 0.0f;
  if (v > 1.0f) return 1.0f;
  return v;
}

static float disturbanceEffect(float disturbance) {
  return powf(clamp01(disturbance), DISTURBANCE_EFFECT_EXPONENT);
}

static float distanceAmount(uint16_t cm) {
  if (cm == 0 || cm >= RADAR_FAR_CM) return 0.0f;
  if (cm <= RADAR_NEAR_CM) return 1.0f;
  return 1.0f - (float)(cm - RADAR_NEAR_CM) / (float)(RADAR_FAR_CM - RADAR_NEAR_CM);
}

static bool radarLinkOk(const RadarReport& radar, uint32_t now) {
  return radar.updatedAt != 0 && now - radar.updatedAt <= 1500;
}

static float radarAmount(const RadarReport& radar, uint32_t now) {
  if (!radarLinkOk(radar, now)) return 0.0f;
  if (radar.movingEnergy < RADAR_MIN_MOVING_ENERGY) return 0.0f;

  if (radar.targetState == 1) {
    return distanceAmount(radar.movingDistance);
  }
  if (radar.targetState == 2) {
    return 0.0f;
  }
  if (radar.targetState == 3) {
    return distanceAmount(radar.movingDistance);
  }
  return 0.0f;
}

static const char* lightOverrideName(uint8_t groupIndex) {
  switch (lightOverrideModes[groupIndex]) {
    case LIGHT_FORCE_ON: return "force_on";
    case LIGHT_FORCE_OFF: return "force_off";
    default: return "auto";
  }
}

static const char* disturbanceOverrideName(uint8_t groupIndex) {
  return disturbanceOverrideModes[groupIndex] == DISTURBANCE_FORCE_ZERO ? "force_zero" : "auto";
}

static float lightAmount(int value, uint8_t groupIndex) {
  if (lightOverrideModes[groupIndex] == LIGHT_FORCE_ON) return 1.0f;
  if (lightOverrideModes[groupIndex] == LIGHT_FORCE_OFF) return 0.0f;

  if (value <= LIGHT_STRONG_THRESHOLD) return 0.0f;
  if (value >= LIGHT_MAX_THRESHOLD) return 1.0f;
  return (float)(value - LIGHT_STRONG_THRESHOLD) / (float)(LIGHT_MAX_THRESHOLD - LIGHT_STRONG_THRESHOLD);
}

static void updateDisturbances(float dt, uint32_t now) {
  lightValues[0] = analogRead(LIGHT1_PIN);
  lightValues[1] = analogRead(LIGHT2_PIN);

  bool anyMovingRadar = false;
  for (uint8_t i = 0; i < INTERACTIVE_SWARM_COUNT; i++) {
    float radarStrength = radarAmount(radars[i], now);
    float lightStrength = lightAmount(lightValues[i], i);
    float target = clamp01(
      max(radarStrength, lightStrength) + min(radarStrength, lightStrength) * 0.5f
    );

    if (disturbanceOverrideModes[i] == DISTURBANCE_FORCE_ZERO) {
      disturbances[i] = 0.0f;
    } else {
      float rate = (target > disturbances[i])
        ? DISTURBANCE_RISE_RATE
        : DISTURBANCE_RECOVERY_RATE;
      disturbances[i] += (target - disturbances[i]) * clamp01(rate * dt);
      disturbances[i] = clamp01(disturbances[i]);
    }

    if (radarStrength > 0.0f) anyMovingRadar = true;
  }

  digitalWrite(ONBOARD_LED, anyMovingRadar ? HIGH : LOW);
}

static uint16_t swarmLength(uint8_t swarmIndex) {
  return SWARM_LED_COUNTS[swarmIndex];
}

static SwarmConfig configForSwarm(uint8_t swarmIndex) {
  SwarmConfig cfg = baseCfg;
  cfg.count = SWARM_FIREFLY_COUNTS[swarmIndex];

  if (swarmIndex == 2) {
    cfg.firefly.maxBrightness = 150;
    cfg.firefly.blinkOnMs = 1100;
    cfg.firefly.blinkOffMs = 2200;
  }

  return cfg;
}

static uint8_t smoothFireflyBrightness(const FireflyConfig& cfg, float phase) {
  float onFraction = (float)cfg.blinkOnMs / (cfg.blinkOnMs + cfg.blinkOffMs);
  if (phase >= onFraction) return 0;

  float t = phase / onFraction;
  float envelope = 0.5f - 0.5f * cosf(TWO_PI * t);
  return (uint8_t)(envelope * cfg.maxBrightness);
}

static void keepBrighterColor(CRGB& target, const CRGB& candidate) {
  target.r = max(target.r, candidate.r);
  target.g = max(target.g, candidate.g);
  target.b = max(target.b, candidate.b);
}

static void renderOneSwarm(uint8_t swarmIndex, uint8_t activeCount, float brightnessScale) {
  uint16_t length = swarmLength(swarmIndex);
  CRGB* targetLeds = swarmLedBuffers[swarmIndex];
  SwarmConfig cfg = configForSwarm(swarmIndex);

  for (uint8_t i = 0; i < activeCount; i++) {
    uint8_t brightness = swarmIndex == 2
      ? smoothFireflyBrightness(cfg.firefly, swarms[swarmIndex].flies[i].phase)
      : fireflyBrightness(cfg.firefly, swarms[swarmIndex].flies[i].phase);
    brightness = (uint8_t)(brightness * brightnessScale);

    int localIdx = (int)(swarms[swarmIndex].flies[i].pos + 0.5f);
    if (localIdx >= 0 && localIdx < length) {
      CRGB fireflyColor = CHSV(
        cfg.firefly.hue,
        cfg.firefly.saturation,
        brightness
      );
      keepBrighterColor(targetLeds[localIdx], fireflyColor);
    }
  }
}

static void renderAllSwarms() {
  FastLED.clear();

  for (uint8_t s = 0; s < SWARM_COUNT; s++) {
    float groupDisturbance = s < INTERACTIVE_SWARM_COUNT ? disturbances[s] : 0.0f;
    float effectStrength = disturbanceEffect(groupDisturbance);
    uint8_t activeCount = (uint8_t)(
      SWARM_FIREFLY_COUNTS[s] - effectStrength * MAX_FIREFLIES_REMOVED
    );
    if (activeCount < 1) activeCount = 1;
    float brightnessScale = 1.0f - effectStrength * MAX_BRIGHTNESS_REDUCTION;
    renderOneSwarm(s, activeCount, brightnessScale);
  }

  FastLED.show();
}

static void setSwarmSync(int swarmIndex, float value) {
  value = clamp01(value / SYNC_ON) * SYNC_ON;

  if (swarmIndex < 0) {
    for (uint8_t i = 0; i < INTERACTIVE_SWARM_COUNT; i++) syncTarget[i] = value;
  } else if (swarmIndex < INTERACTIVE_SWARM_COUNT) {
    syncTarget[swarmIndex] = value;
  }

  // Swarm 3 是永久自然背景：独立闪烁，不接受外部同步控制。
  syncTarget[2] = SYNC_OFF;
}

static bool setLightOverride(uint8_t groupIndex, const String& value, String& appliedAction) {
  if (groupIndex >= INTERACTIVE_SWARM_COUNT) return false;

  if (value == "auto") lightOverrideModes[groupIndex] = LIGHT_AUTO;
  else if (value == "force_on") lightOverrideModes[groupIndex] = LIGHT_FORCE_ON;
  else if (value == "force_off") lightOverrideModes[groupIndex] = LIGHT_FORCE_OFF;
  else return false;

  appliedAction = "light_" + String(groupIndex + 1) + "_" + value;
  return true;
}

static bool setDisturbanceOverride(uint8_t groupIndex, const String& value,
                                   String& appliedAction) {
  if (groupIndex >= INTERACTIVE_SWARM_COUNT) return false;

  if (value == "force_zero") {
    disturbanceOverrideModes[groupIndex] = DISTURBANCE_FORCE_ZERO;
    disturbances[groupIndex] = 0.0f;
  } else if (value == "auto") {
    disturbanceOverrideModes[groupIndex] = DISTURBANCE_AUTO;
  } else {
    return false;
  }

  appliedAction = "disturbance_" + String(groupIndex + 1) + "_" + value;
  return true;
}

static bool parseUnityCommand(String msg, String& commandId, String& appliedAction) {
  msg.trim();
  if (msg.length() == 0) return false;

  int swarmIndex = -1; // 默认控制两个互动 swarm
  float syncValue = -1.0f;
  bool recognized = false;

  int start = 0;
  while (start < msg.length()) {
    int comma = msg.indexOf(',', start);
    if (comma < 0) comma = msg.length();

    String part = msg.substring(start, comma);
    int colon = part.indexOf(':');
    if (colon > 0) {
      String key = part.substring(0, colon);
      String value = part.substring(colon + 1);
      key.trim();
      value.trim();

      if (key == "id") {
        commandId = value;
      } else if (key == "swarm") {
        if (value == "all") {
          swarmIndex = -1;
        } else {
          int parsed = value.toInt();
          if (parsed >= 1 && parsed <= INTERACTIVE_SWARM_COUNT) swarmIndex = parsed - 1;
          else swarmIndex = -2;
        }
      } else if (key == "sync") {
        syncValue = value.toFloat();
      } else if (key == "cmd") {
        if (value == "sync_start") syncValue = SYNC_ON;
        else if (value == "sync_stop") syncValue = SYNC_OFF;
        else if (value == "ping") {
          recognized = true;
          appliedAction = "ping";
        }
      } else if (key == "light1") {
        recognized = setLightOverride(0, value, appliedAction) || recognized;
      } else if (key == "light2") {
        recognized = setLightOverride(1, value, appliedAction) || recognized;
      } else if (key == "disturbance1") {
        recognized = setDisturbanceOverride(0, value, appliedAction) || recognized;
      } else if (key == "disturbance2") {
        recognized = setDisturbanceOverride(1, value, appliedAction) || recognized;
      }
    }

    start = comma + 1;
  }

  if (syncValue >= 0.0f && swarmIndex >= -1) {
    setSwarmSync(swarmIndex, syncValue);
    recognized = true;
    appliedAction = syncValue > 0.0f ? "sync_start" : "sync_stop";
    appliedAction += "_swarm_";
    if (swarmIndex < 0) appliedAction += "all_interactive";
    else appliedAction += String(swarmIndex + 1);
    Serial.print("UNITY_COMMAND ");
    Serial.print(msg);
    Serial.print(" -> sync ");
    Serial.println(syncValue, 2);
  }

  if (msg.indexOf("light1:") >= 0 || msg.indexOf("light2:") >= 0) {
    Serial.print("UNITY_LIGHT_OVERRIDES ");
    Serial.print(lightOverrideName(0));
    Serial.print(" ");
    Serial.println(lightOverrideName(1));
  }

  if (msg.indexOf("disturbance1:") >= 0 || msg.indexOf("disturbance2:") >= 0) {
    Serial.print("UNITY_DISTURBANCE_OVERRIDES ");
    Serial.print(disturbanceOverrideName(0));
    Serial.print(" ");
    Serial.println(disturbanceOverrideName(1));
  }

  return recognized;
}

static void sendUnityCommandAck(IPAddress unityIP, const String& commandId,
                                bool accepted, const String& appliedAction) {
  String ackId = commandId.length() > 0 ? commandId : "legacy";
  String action = appliedAction.length() > 0 ? appliedAction : "unknown_command";
  float overallDisturbance = max(disturbances[0], disturbances[1]);
  String ack = "type:ack,id:" + ackId +
               ",status:" + String(accepted ? "ok" : "error") +
               ",action:" + action +
               ",disturb:" + String(overallDisturbance, 2) +
               ",disturb1:" + String(disturbances[0], 2) +
               ",disturb2:" + String(disturbances[1], 2) +
               ",disturbanceOverride1:" + String(disturbanceOverrideName(0)) +
               ",disturbanceOverride2:" + String(disturbanceOverrideName(1));

  telemetryUdp.beginPacket(unityIP, TELEMETRY_PORT);
  telemetryUdp.print(ack);
  telemetryUdp.endPacket();

  Serial.print("UNITY_ACK ");
  Serial.println(ack);
}

static void updateUnityCommands() {
#if ENABLE_WIFI_UDP
  if (!commandUdpStarted) return;

  int packetSize = commandUdp.parsePacket();
  if (packetSize <= 0) return;

  IPAddress unityIP = commandUdp.remoteIP();

  char buffer[128];
  int len = commandUdp.read(buffer, sizeof(buffer) - 1);
  if (len <= 0) return;

  buffer[len] = '\0';
  lastUnityIP = unityIP;
  hasUnityClient = true;

  String commandId;
  String appliedAction;
  bool accepted = parseUnityCommand(String(buffer), commandId, appliedAction);
  sendUnityCommandAck(unityIP, commandId, accepted, appliedAction);
#endif
}

static IPAddress calculateBroadcastIP() {
  IPAddress ip = WiFi.localIP();
  IPAddress mask = WiFi.subnetMask();
  return IPAddress(
    ip[0] | (uint8_t)~mask[0],
    ip[1] | (uint8_t)~mask[1],
    ip[2] | (uint8_t)~mask[2],
    ip[3] | (uint8_t)~mask[3]
  );
}

static void startUnityUdpIfNeeded() {
#if ENABLE_WIFI_UDP
  if (commandUdpStarted || WiFi.status() != WL_CONNECTED) return;

  broadcastIP = calculateBroadcastIP();
  commandUdpStarted = commandUdp.begin(COMMAND_PORT) == 1;

  Serial.print("WiFi connected: ");
  Serial.println(WiFi.localIP());
  Serial.print("WiFi broadcast: ");
  Serial.println(broadcastIP);
  Serial.print("Unity command UDP port: ");
  if (commandUdpStarted) Serial.println(COMMAND_PORT);
  else Serial.println("FAILED");
#endif
}

static void updateWifiConnection(uint32_t now) {
#if ENABLE_WIFI_UDP
  if (WiFi.status() == WL_CONNECTED) {
    startUnityUdpIfNeeded();
    return;
  }

  if (commandUdpStarted) {
    commandUdp.stop();
    commandUdpStarted = false;
    hasUnityClient = false;
    Serial.println("WiFi disconnected; retrying.");
  }

  if (now - lastWifiAttemptMs >= 10000) {
    lastWifiAttemptMs = now;
    WiFi.disconnect();
    WiFi.begin(WIFI_SSID, WIFI_PASS);
    Serial.println("Retrying WiFi connection...");
  }
#endif
}

static void updateSwarmSync(float dt) {
  for (uint8_t i = 0; i < SWARM_COUNT; i++) {
    syncCurrent[i] +=
      (syncTarget[i] - syncCurrent[i]) * clamp01(dt * SYNC_TRANSITION_RATE);
  }
}

static const char* radarTargetDisplayName(uint8_t state) {
  switch (state) {
    case 0: return "None";
    case 1: return "Moving";
    case 2: return "Still";
    case 3: return "Both";
    default: return "Unknown";
  }
}

static const char* lightOverrideDisplayName(uint8_t groupIndex) {
  switch (lightOverrideModes[groupIndex]) {
    case LIGHT_FORCE_ON: return "Force on";
    case LIGHT_FORCE_OFF: return "Force off";
    default: return "Auto";
  }
}

static const char* disturbanceOverrideDisplayName(uint8_t groupIndex) {
  return disturbanceOverrideModes[groupIndex] == DISTURBANCE_FORCE_ZERO
    ? "Force zero"
    : "Auto";
}

static void printGroupTelemetry(uint8_t groupIndex, uint32_t now) {
  Serial.print("Group ");
  Serial.println(groupIndex + 1);
  Serial.print("Radar link: ");
  Serial.println(radarLinkOk(radars[groupIndex], now) ? "Ok" : "No data");
  Serial.print("Target: ");
  Serial.println(radarTargetDisplayName(radars[groupIndex].targetState));
  Serial.print("Distance: ");
  Serial.print(radars[groupIndex].detectDistance);
  Serial.println(" cm");
  Serial.print("Moving energy: ");
  Serial.println(radars[groupIndex].movingEnergy);
  Serial.print("Light: ");
  Serial.println(lightValues[groupIndex]);
  Serial.print("Disturbance: ");
  Serial.println(disturbances[groupIndex], 2);
  Serial.print("Light override: ");
  Serial.println(lightOverrideDisplayName(groupIndex));
  Serial.print("Disturbance override: ");
  Serial.println(disturbanceOverrideDisplayName(groupIndex));
}

static void sendTelemetry(uint32_t now) {
  if (now - lastTelemetryMs < 1000) return;
  lastTelemetryMs = now;

  bool radar1LinkOk = radarLinkOk(radars[0], now);
  bool radar2LinkOk = radarLinkOk(radars[1], now);
  uint8_t primaryIndex = disturbances[1] > disturbances[0] ? 1 : 0;
  int strongestLight = max(lightValues[0], lightValues[1]);
  float overallDisturbance = max(disturbances[0], disturbances[1]);

  printGroupTelemetry(0, now);
  Serial.println();
  printGroupTelemetry(1, now);
  Serial.println();
  Serial.println("Background swarm: Natural");
  Serial.println();

#if ENABLE_WIFI_UDP
  if (WiFi.status() == WL_CONNECTED) {
    String msg = "radarLink:" + String((radar1LinkOk || radar2LinkOk) ? "ok" : "no_data") +
                 ",target:" + String(radarTargetName(radars[primaryIndex].targetState)) +
                 ",dist:" + String(radars[primaryIndex].detectDistance) +
                 ",radar1Link:" + String(radar1LinkOk ? "ok" : "no_data") +
                 ",target1:" + String(radarTargetName(radars[0].targetState)) +
                 ",dist1:" + String(radars[0].detectDistance) +
                 ",movingEnergy1:" + String(radars[0].movingEnergy) +
                 ",radar2Link:" + String(radar2LinkOk ? "ok" : "no_data") +
                 ",target2:" + String(radarTargetName(radars[1].targetState)) +
                 ",dist2:" + String(radars[1].detectDistance) +
                 ",movingEnergy2:" + String(radars[1].movingEnergy) +
                 ",light:" + String(strongestLight) +
                 ",light1:" + String(lightValues[0]) +
                 ",light2:" + String(lightValues[1]) +
                 ",lightOverride1:" + String(lightOverrideName(0)) +
                 ",lightOverride2:" + String(lightOverrideName(1)) +
                 ",disturb:" + String(overallDisturbance, 2) +
                 ",disturb1:" + String(disturbances[0], 2) +
                 ",disturb2:" + String(disturbances[1], 2) +
                 ",disturbanceOverride1:" + String(disturbanceOverrideName(0)) +
                 ",disturbanceOverride2:" + String(disturbanceOverrideName(1)) +
                 ",sync1:" + String(syncCurrent[0], 2) +
                 ",sync2:" + String(syncCurrent[1], 2) +
                 ",sync3:" + String(syncCurrent[2], 2);
    telemetryUdp.beginPacket(broadcastIP, TELEMETRY_PORT);
    telemetryUdp.print(msg);
    telemetryUdp.endPacket();

    // 收到 Unity 命令后同时单播，避免局域网屏蔽广播回包。
    if (hasUnityClient) {
      telemetryUdp.beginPacket(lastUnityIP, TELEMETRY_PORT);
      telemetryUdp.print(msg);
      telemetryUdp.endPacket();
    }
  }
#endif
}

static void setupWifiIfEnabled() {
#if ENABLE_WIFI_UDP
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  lastWifiAttemptMs = millis();
  Serial.print("Connecting WiFi");

  uint32_t start = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - start < 12000) {
    delay(300);
    Serial.print(".");
  }

  Serial.println();
  if (WiFi.status() == WL_CONNECTED) {
    startUnityUdpIfNeeded();
  } else {
    Serial.println("WiFi not connected yet; LED and serial still run, WiFi will retry.");
  }
#endif
}

void setup() {
  Serial.begin(115200);
  delay(500);

  pinMode(ONBOARD_LED, OUTPUT);
  pinMode(LIGHT1_PIN, INPUT);
  pinMode(LIGHT2_PIN, INPUT);
  digitalWrite(ONBOARD_LED, LOW);

  Serial.println();
  Serial.println("Fireflies main firmware");
  Serial.println("2 radars + 2 light sensors + 3 swarms + optional UDP");

  Serial2.begin(RADAR_BAUD, SERIAL_8N1, RADAR1_RX_PIN, RADAR1_TX_PIN);
  radar2Serial.begin(RADAR_BAUD, SERIAL_8N1, RADAR2_RX_PIN, RADAR2_TX_PIN);
  setupWifiIfEnabled();

  FastLED.addLeds<LED_TYPE, SWARM1_DATA_PIN, COLOR_ORDER>(swarm1Leds, SWARM1_LED_COUNT)
         .setCorrection(TypicalLEDStrip);
  FastLED.addLeds<LED_TYPE, SWARM2_DATA_PIN, COLOR_ORDER>(swarm2Leds, SWARM2_LED_COUNT)
         .setCorrection(TypicalLEDStrip);
  FastLED.addLeds<LED_TYPE, SWARM3_DATA_PIN, COLOR_ORDER>(swarm3Leds, SWARM3_LED_COUNT)
         .setCorrection(TypicalLEDStrip);
  FastLED.setBrightness(255);
  FastLED.clear(true);

  randomSeed(analogRead(0));
  for (uint8_t i = 0; i < SWARM_COUNT; i++) {
    SwarmConfig initCfg = configForSwarm(i);
    swarmInit(swarms[i], initCfg, swarmLength(i), millis());
  }
  lastFrameTime = millis();
}

void loop() {
  uint32_t now = millis();
  float dt = (now - lastFrameTime) / 1000.0f;
  lastFrameTime = now;
  if (dt > 0.1f) dt = 0.1f;

  updateRadars();
  updateWifiConnection(now);
  updateUnityCommands();
  updateDisturbances(dt, now);
  updateSwarmSync(dt);

  for (uint8_t s = 0; s < SWARM_COUNT; s++) {
    SwarmConfig updateCfg = configForSwarm(s);
    float groupDisturbance = s < INTERACTIVE_SWARM_COUNT ? disturbances[s] : 0.0f;
    float effectStrength = disturbanceEffect(groupDisturbance);
    updateCfg.firefly.speedPerSec =
      baseCfg.firefly.speedPerSec + effectStrength * MAX_SPEED_INCREASE;
    updateCfg.couplingStrength =
      syncCurrent[s] * (1.0f - effectStrength * MAX_COUPLING_REDUCTION);
    float syncOffAmount = s < INTERACTIVE_SWARM_COUNT
      ? clamp01(1.0f - syncCurrent[s] / SYNC_ON)
      : 0.0f;
    updateCfg.phaseDisruptionPerSec =
      max(effectStrength, syncOffAmount) * MAX_PHASE_DISRUPTION_PER_SEC;
    swarmUpdate(swarms[s], updateCfg, dt, now, swarmLength(s));
  }

  renderAllSwarms();
  sendTelemetry(now);

  delay(16);
}
