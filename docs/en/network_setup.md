# Network Setup

## 1 Mobile Hotspot

The computer and the ESP32 must connect to the same mobile hotspot.

The ESP32 WiFi hardware used by this project supports 2.4 GHz only. Arduino IDE is used to compile and upload the firmware. The frequency limitation comes from the ESP32 hardware.

### iPhone

Open Personal Hotspot and turn on Maximize Compatibility. This disables 5 GHz and restricts the hotspot to 2.4 GHz.

### Android

Select the 2.4 GHz band in the hotspot settings, or enable Compatibility mode. Menu names vary between phone manufacturers.

If the hotspot is 5 GHz only, the ESP32 cannot connect.

## 2 Enter the Hotspot Information in Arduino

Open the main firmware file.

`firmware/fireflies_main/fireflies_main.ino`

Confirm that WiFi control is enabled.

```cpp
#define ENABLE_WIFI_UDP 1
```

In the same file, enter the mobile hotspot name and password.

```cpp
const char* WIFI_SSID = "HOTSPOT_NAME";
const char* WIFI_PASS = "HOTSPOT_PASSWORD";
```

The name and password are case sensitive and must exactly match the mobile hotspot.

## 3 Connect Windows to the Hotspot

1. Connect the Windows computer to the mobile hotspot.

2. Open Windows Settings and go to Network and Internet.

3. Open the properties of the connected WiFi network.

4. Set the network profile to Private.

Use the Private profile only when the hotspot is controlled by you or the instructor.

## 4 Unity Network Configuration

Open the project with Unity 6000.4.6f1 and open the Communication scene.

In the Hierarchy, select `ESP32 Receiver`.

In the Inspector, find `Esp32UdpReceiver` and confirm these settings.

```text
Telemetry Port    4212
Esp32 Address     255.255.255.255
Command Port      4211
```

## 5 Startup Order

1. Turn on the 2.4 GHz mobile hotspot.

2. Connect the Windows computer to the hotspot.

3. Power on the ESP32.

4. Open the Communication scene in Unity.

5. Click the Play button at the top of Unity to run the Communication scene.

6. Confirm that the connection state changes from `Waiting for ESP32` to `Connected`.

If Unity displays `Connected`, the ESP32 and Unity have established network communication.

## 6 Connection Result Examples

### Successful Connection

Unity displays a state similar to this.

```text
Connected - 192.168.x.x
```

The ESP32 Serial Monitor displays messages similar to these.

```text
WiFi connected: 192.168.x.x
Unity command UDP port: 4211
```

### Failed Connection

If Unity remains in this state, it has not received ESP32 data.

```text
Waiting for ESP32
```

If Unity was connected but stops receiving data, it displays this state.

```text
Disconnected
```

If the ESP32 cannot connect to the hotspot, the Serial Monitor displays this message.

```text
WiFi not connected yet; LED and serial still run, WiFi will retry.
```

First check that the hotspot uses 2.4 GHz. Then check the hotspot name and password in the Arduino firmware.

[Return to English Documentation](README.md)
