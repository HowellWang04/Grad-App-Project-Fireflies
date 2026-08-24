# Fireflies Codex Guide

## Project Overview

Fireflies is an interactive light-pollution art installation. It uses an ESP32, addressable LEDs, human-presence sensing, light sensing, sound/audio, and Unity control/BGM to make a firefly swarm scatter under bright/noisy/human activity and recover when darkness and quiet return.

The emotional goal matters as much as the technical one: changes should preserve a subtle sense of ecological loss and recovery, not turn the piece into a simple sensor demo.

## Repository Layout

- `firmware/fireflies_main/` contains the final ESP32 firmware, including LED swarm behavior, radar input, light input, and Unity UDP control.
- `unity/FirefliesControl/` contains the Unity control/BGM project. Treat Unity-generated directories such as `Library/`, `Temp/`, `Logs/`, `obj/`, and `PackageCache/` as generated output unless the user explicitly asks to inspect them.
- `docs/` contains interaction design, todo, and final-version planning notes.
- `memory/` contains durable project notes and hardware gotchas. Read it before changing sensor code.
- `.claude/` and `CLAUDE.md` are legacy Claude setup files kept only for reference/compatibility.

## Hardware Facts

- MCU: ESP32.
- LEDs: WS2812B / FastLED. The left-zone Swarm 1 has 60 LEDs on GPIO14,
  the right-zone Swarm 2 has 60 LEDs on GPIO13, and the natural-background
  Swarm 3 has 300 LEDs on GPIO27.
- Swarm 1 is affected only by radar 1 and light sensor 1. Swarm 2 is affected
  only by radar 2 and light sensor 2. The two interaction groups never modify
  each other's LED behavior.
- Swarm 3 contains 35 independently blinking fireflies and is a permanent
  natural-state background. It has no phase coupling and ignores both sensor
  groups and Unity synchronization/override commands.
- Audio target: DFPlayer Mini with MicroSD and speaker.
- Interaction targets: human presence, flashlight/light intensity, and loud urban noise should make the fireflies scatter, flee, or fade; calm darkness should let them return.
- Important radar note: current memory says the HLK-LD2412 radar uses UART `115200` baud, not `256000`. Do not copy LD2410/LD2410C baud defaults into LD2412 sketches.
- The final firmware currently targets two HLK-LD2410B modules at `256000`
  baud. Radar 1 TX -> GPIO32 and RX -> GPIO33. Radar 2 TX -> GPIO25 and
  RX -> GPIO26.
- For WiFi plus analog light sensing, prefer ADC1 pins. Light sensor 1 uses
  GPIO34 and light sensor 2 uses GPIO35.
- HC-SR04 Echo is 5V and must be divided down before entering an ESP32 GPIO.

## Build And Flash

Use Arduino IDE 2.x unless the user asks for another workflow.

- Board: ESP32 Dev Module.
- Partition scheme: Huge APP (3MB No OTA/1MB SPIFFS).
- Upload speed: 115200.
- Install libraries through Arduino Library Manager as needed:
  - `FastLED`
  - `DFRobotDFPlayerMini`
  - `LD2412` by Trent Tobias when working with the LD2412 radar

There is no single repository-wide automated test command right now. For firmware changes, verify by compiling `firmware/fireflies_main/fireflies_main.ino` in Arduino IDE or with an equivalent Arduino CLI command if available.

## Coding Conventions

- Keep Arduino code small and hardware-oriented. Prefer clear constants and comments near pin mappings, sensor thresholds, and wiring constraints.
- Preserve the existing split between pure state logic (`Firefly.cpp`, `FireflySwarm.cpp`) and hardware/rendering code in `.ino` files.
- In swarm code, keep multiple fireflies independent unless deliberately changing synchronization behavior. The current swarm uses phase state per firefly plus coupling strength.
- Use Chinese comments when editing nearby Chinese-commented firmware; do not rewrite existing comments into English just for style consistency.
- Avoid adding new production dependencies unless the project clearly needs them.
- Do not commit WiFi passwords, serial numbers, API keys, or private network details.

## Design Principles

- Emotional over technical: the installation should feel like witnessing loss and return.
- Subtlety first: sensor responses should be gradual, not hard on/off switches.
- Reversibility: darkness and silence should always allow recovery.
- Low-light baseline: the installation should provide its own primary light source.

## Codex Workflow

- Start by reading this file and the relevant notes in `memory/`.
- Before broad searches, exclude Unity generated folders listed above.
- For hardware claims that could be model-specific, verify against the exact module name in `memory/` or the sketch being changed.
- Keep changes scoped. If asked to migrate or refactor, avoid reformatting unrelated Arduino or Unity-generated files.
- After edits, report what was changed and how it was verified. If physical hardware or Arduino IDE compilation is unavailable, say so plainly.
