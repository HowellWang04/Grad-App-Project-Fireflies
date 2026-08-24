# Fireflies Main Firmware

This is the formal firmware starting point. It combines:

- WS2812B firefly swarm animation
- LD2410B moving / still / distance detection
- TEMT6000 or analog light sensor input
- optional UDP telemetry for Unity or desktop debugging
- Unity UI commands for the two interactive swarms

## Arduino IDE Settings

- Board: `ESP32 Dev Module`
- Partition Scheme: `Huge APP (3MB No OTA/1MB SPIFFS)`
- Upload Speed: `115200`

The final firmware is larger than the default application partition. Selecting
the default partition can produce `text section exceeds available space` even
though the ESP32 still has enough total flash.

## Wiring

| Device | ESP32 pin | Notes |
|---|---|---|
| Swarm 1 WS2812B DIN | GPIO14 | left interactive strip |
| Swarm 2 WS2812B DIN | GPIO13 | right interactive strip |
| Swarm 3 WS2812B DIN | GPIO27 | third physical LED strip |
| Light sensor 1 SIG | GPIO34 | left zone; controls Swarm 1 only |
| Light sensor 2 SIG | GPIO35 | right zone; controls Swarm 2 only |
| LD2410B 1 TX | GPIO32 | left zone; Radar 1 TX to ESP32 RX; controls Swarm 1 only |
| LD2410B 1 RX | GPIO33 | Radar 1 RX to ESP32 TX |
| LD2410B 2 TX | GPIO25 | right zone; Radar 2 TX to ESP32 RX; controls Swarm 2 only |
| LD2410B 2 RX | GPIO26 | Radar 2 RX to ESP32 TX |
| All GND | GND | Common ground is required |

Avoid GPIO12 for radar tests. It is an ESP32 boot strapping pin and previously caused upload / flash verification trouble.

LED counts are configured as follows:

- Swarm 1: 60 LEDs
- Swarm 2: 60 LEDs
- Swarm 3: 300 LEDs
- Total: 420 LEDs
- Swarm 1: 8 fireflies
- Swarm 2: 8 fireflies
- Swarm 3: 35 fireflies

Do not power these strips from the ESP32 5V/VIN pin. At full white, 420
WS2812B LEDs can theoretically draw about 25.2 A. Use a properly sized
external 5V supply, connect all grounds together, and inject power at several
points along the 300-LED strip to control voltage drop.

## Behavior

- Swarm 1 uses only radar 1 and light sensor 1 to calculate `disturbance1`.
- Swarm 2 uses only radar 2 and light sensor 2 to calculate `disturbance2`.
- The two groups are independent: activity in one group never changes the other strip.
- Still targets are reported but do not contribute to either disturbance value.
- Swarm 3 is a permanent natural background with 35 independently blinking
  fireflies. It always runs with zero disturbance and zero synchronization.
- Unity can start or stop synchronization only for Swarm 1, Swarm 2, or both
  interactive swarms. Swarm 3 cannot be selected or overridden.

## UDP

UDP is disabled by default. Enable it when Unity needs to control swarm synchronization:

```cpp
#define ENABLE_WIFI_UDP 0
```

To send debug data to Unity, set it to `1`, then fill in:

```cpp
const char* WIFI_SSID = "YOUR_WIFI_NAME";
const char* WIFI_PASS = "YOUR_WIFI_PASSWORD";
```

Do not commit real WiFi passwords.

## Unity Commands

ESP32 listens for Unity commands on UDP port `4211` when UDP is enabled.

Recommended Unity UI:

- Dropdown: `All Interactive`, `Swarm 1`, `Swarm 2`
- Button: `Start Sync`
- Button: `Stop Sync`
- Optional Text: last sent command

Command examples:

```text
swarm:all,cmd:sync_start,id:a1b2c3d4
swarm:all,cmd:sync_stop,id:a1b2c3d5
swarm:1,cmd:sync_start,id:a1b2c3d6
light1:auto,id:a1b2c3d7
light2:force_on,id:a1b2c3d8
disturbance1:force_zero,id:a1b2c3da
disturbance2:auto,id:a1b2c3db
cmd:ping,id:a1b2c3dc
```

Unity 会为每条命令生成唯一 `id`。ESP32 执行后向 Unity 的 `4212`
端口单播回传确认，例如：

```text
type:ack,id:a1b2c3d4,status:ok,action:sync_start_swarm_all_interactive,disturb:0.42,disturb1:0.42,disturb2:0.10
```

ESP32 收到 Unity 命令后会记住 Unity IP，随后将遥测同时广播和单播到
`4212`，避免局域网禁止广播回包时 Unity 长期停在 `Waiting for ESP32`。

Swarm IDs:

| Value | Meaning |
|---|---|
| `all` | both interactive swarms |
| `1` | first LED segment |
| `2` | second LED segment |

Telemetry is sent to UDP port `4212`.

Light sensor override:

| Command | Meaning |
|---|---|
| `light1:auto` | use physical light sensor 1 for Swarm 1 |
| `light1:force_on` | force light pollution on for Swarm 1 |
| `light1:force_off` | ignore physical light sensor 1 |
| `light2:auto` | use physical light sensor 2 for Swarm 2 |
| `light2:force_on` | force light pollution on for Swarm 2 |
| `light2:force_off` | ignore physical light sensor 2 |

Disturbance override commands follow the same group numbering:

```text
disturbance1:force_zero
disturbance1:auto
disturbance2:force_zero
disturbance2:auto
```
