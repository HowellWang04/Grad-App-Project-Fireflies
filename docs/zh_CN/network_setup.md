# 网络设置

## 1 手机热点

电脑和 ESP32 必须连接同一个手机热点。

本项目使用的 ESP32 WiFi 硬件只支持 2.4 GHz。Arduino IDE 只是用来编译和上传程序，频段限制来自 ESP32 本身。

### iPhone

打开个人热点中的“最大兼容性”。该选项会关闭 5 GHz，并将热点限制为 2.4 GHz。

### Android

在热点设置中选择 2.4 GHz 频段，或开启兼容模式。不同手机品牌的菜单名称可能不同。

如果热点只有 5 GHz，ESP32 将无法连接。

## 2 在 Arduino 中填写热点信息

打开主固件文件。

`firmware/fireflies_main/fireflies_main.ino`

确认 WiFi 控制已启用。

```cpp
#define ENABLE_WIFI_UDP 1
```

在同一个文件中填写手机热点名称和密码。

```cpp
const char* WIFI_SSID = "热点名称";
const char* WIFI_PASS = "热点密码";
```

名称和密码必须与手机热点完全一致，并且区分大小写。

## 3 Windows 连接热点

1. 将 Windows 电脑连接到手机热点。

2. 打开 Windows 设置，进入网络和 Internet。

3. 打开当前 WiFi 的属性。

4. 将网络配置文件设置为专用网络。

只有在热点由自己或老师控制时才使用专用网络。

## 4 Unity 网络配置

使用 Unity 6000.4.6f1 打开项目，并打开 Communication 场景。

在 Hierarchy 中选择 `ESP32 Receiver`。

在 Inspector 中找到 `Esp32UdpReceiver`，确认以下设置。

```text
Telemetry Port    4212
Esp32 Address     255.255.255.255
Command Port      4211
```

## 5 连接顺序

1. 开启手机 2.4 GHz 热点。

2. 让 Windows 电脑连接该热点。

3. 给 ESP32 上电。

4. 打开 Unity 的 Communication 场景。

5. 点击 Unity 顶部的 Play 按钮，运行 Communication 场景。

6. 确认连接状态从 `Waiting for ESP32` 变为 `Connected`。

如果显示 `Connected`，说明 ESP32 与 Unity 已经建立网络通信。

## 6 连接结果示例

### 连接成功

Unity 状态显示类似下面的内容。

```text
Connected - 192.168.x.x
```

ESP32 串口监视器中可以看到类似下面的内容。

```text
WiFi connected: 192.168.x.x
Unity command UDP port: 4211
```

### 连接失败

如果 Unity 一直显示下面的状态，说明还没有收到 ESP32 的数据。

```text
Waiting for ESP32
```

如果已经连接过但超过一段时间没有收到数据，Unity 会显示。

```text
Disconnected
```

如果 ESP32 没有连上热点，串口监视器会显示。

```text
WiFi not connected yet; LED and serial still run, WiFi will retry.
```

这时先检查手机热点是否为 2.4 GHz，再检查 Arduino 固件中的热点名称和密码。

[返回中文文档](README.md)
