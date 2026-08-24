/*
  Esp32UdpReceiver.cs
  Unity 端：监听 ESP32 UDP 数据，按光敏值在自然声/城市声之间交叉淡化。

  音频逻辑:
    - Auto: 按传感器 / disturbance 自动混合自然声与城市声。
    - Force On: 忽略互动逻辑，强制打开对应声音。
    - Force Off: 忽略互动逻辑，强制关闭对应声音。
*/

using UnityEngine;
using TMPro;
using UnityEngine.UI;
using UnityEngine.Serialization;
using System.Net;
using System.Net.NetworkInformation;
using System.Net.Sockets;
using System.Text;
using System.Threading;
using System;
using System.Collections.Generic;

public class Esp32UdpReceiver : MonoBehaviour
{
    private const int TelemetryPort = 4212;
    private static Esp32UdpReceiver activeInstance;

    public static string DiscoveredEsp32Address { get; private set; } = "";
    public static string PreferredEsp32Address { get; private set; } = "255.255.255.255";

    public enum OverrideMode
    {
        Auto,
        ForceOn,
        ForceOff
    }

    [InspectorName("Telemetry Port (fixed)")]
    public int port = TelemetryPort;
    public string esp32Address = "255.255.255.255";
    public int esp32CommandPort = 4211;

    [Header("音频")]
    public AudioClip natureClip;     // 常开循环（自然声）
    public AudioClip cityClip;       // 按光敏淡入淡出（城市声）
    public int lightThreshold = 500; // 切换阈值
    public float fadeSeconds = 2.5f; // 淡入/淡出时长（秒）

    [Header("最高权限覆盖")]
    public TMP_Dropdown bgmSystemDropdown;
    public TMP_Dropdown natureSoundDropdown;
    public TMP_Dropdown cityNoiseDropdown;
    [InspectorName("Light Sensor 1 Dropdown")]
    public TMP_Dropdown lightSensorDropdown;
    public TMP_Dropdown lightSensor2Dropdown;
    public Button applySettingsButton;
    [InspectorName("Disturbance 1 Zero Button")]
    public Button disturbanceZeroButton;
    public Button disturbance2ZeroButton;

    [Header("连接反馈")]
    public float disconnectTimeoutSeconds = 3f;
    public float handshakeIntervalSeconds = 2f;
    public float networkRetrySeconds = 1f;
    public string connectionState = "Waiting for ESP32";
    public string connectedAddress = "";

    // 最新传感器数据
    public int distance = -1;
    public int distance1 = -1;
    public int distance2 = -1;
    public int movingEnergy1 = -1;
    public int movingEnergy2 = -1;
    [FormerlySerializedAs("light")]
    [InspectorName("Light")]
    public int lightValue = -1;
    public int light1 = -1;
    public int light2 = -1;
    public float disturbance = -1f;
    public float disturbance1 = -1f;
    public float disturbance2 = -1f;
    public string state = "";
    public string target = "";
    public string radarLink = "";
    public string radar1Link = "";
    public string radar2Link = "";
    public string target1 = "";
    public string target2 = "";
    public string disturbanceOverride = "auto";
    public string lightOverride1 = "auto";
    public string lightOverride2 = "auto";
    public string disturbanceOverride1 = "auto";
    public string disturbanceOverride2 = "auto";

    private UdpClient udp;
    private UdpClient commandSender;
    private Thread receiveThread;
    private volatile bool running;
    private readonly object receiveStateLock = new object();
    private bool packetReceivedSinceUpdate;
    private string pendingRemoteAddress = "";
    private string pendingReceiveError = "";
    private bool hasReceivedPacket;
    private float lastPacketTime;
    private float nextHandshakeTime;
    private float nextNetworkRetryTime;
    private bool networkStartFailureReported;
    private List<string> handshakeTargets = new List<string>();
    private bool discoveryLogWritten;
    private string reportedRadarLink = "";
    private string reportedRadar1Link = "";
    private string reportedRadar2Link = "";
    private readonly Queue<CommandAcknowledgement> pendingAcknowledgements =
        new Queue<CommandAcknowledgement>();

    private AudioSource natureSource;
    private AudioSource citySource;
    private OverrideMode appliedBgmMode = OverrideMode.Auto;
    private OverrideMode appliedNatureMode = OverrideMode.Auto;
    private OverrideMode appliedCityMode = OverrideMode.Auto;
    private readonly OverrideMode[] appliedLightModes =
        { OverrideMode.Auto, OverrideMode.Auto };
    private bool hasStarted;
    private readonly bool[] forceDisturbanceZero = { false, false };
    private readonly TMP_Text[] disturbanceZeroButtonLabels = new TMP_Text[2];
    private readonly string[] pendingDisturbanceCommandIds = { "", "" };
    private readonly float[] pendingDisturbanceCommandTimes = new float[2];
    private const float CommandAckTimeoutSeconds = 3f;

    private class CommandAcknowledgement
    {
        public string id;
        public string status;
        public string action;
        public string remoteAddress;
    }

    void Awake()
    {
        // 已放进场景的组件可能仍序列化着旧端口，运行时统一使用正式协议端口。
        port = TelemetryPort;

        if (activeInstance != null && activeInstance != this)
        {
            Debug.LogError("Duplicate Esp32UdpReceiver detected. Disabling " + name + ".");
            enabled = false;
            return;
        }

        activeInstance = this;
        // 兼容关闭 Domain Reload 的 Play Mode：先释放同一实例可能保留的旧 socket。
        StopNetwork();
    }

    void Start()
    {
        // 自然声：常开、循环、满音量
        natureSource = gameObject.AddComponent<AudioSource>();
        natureSource.clip = natureClip;
        natureSource.loop = true;
        natureSource.volume = 1f;
        natureSource.Play();

        // 城市声：循环，初始音量 0；先 Play 再 Pause，停在开头并保留进度
        citySource = gameObject.AddComponent<AudioSource>();
        citySource.clip = cityClip;
        citySource.loop = true;
        citySource.volume = 0f;
        citySource.Play();
        citySource.Pause();

        hasStarted = true;
        StartNetwork();

        SetupOverrideDropdown(bgmSystemDropdown);
        SetupOverrideDropdown(natureSoundDropdown);
        SetupOverrideDropdown(cityNoiseDropdown);
        SetupOverrideDropdown(lightSensorDropdown);
        SetupOverrideDropdown(lightSensor2Dropdown);

        if (applySettingsButton != null)
            applySettingsButton.onClick.AddListener(ApplyOverrideSettings);
        else
            Debug.LogWarning("Esp32UdpReceiver: applySettingsButton is not assigned.");

        if (disturbanceZeroButton != null)
        {
            disturbanceZeroButtonLabels[0] = disturbanceZeroButton.GetComponentInChildren<TMP_Text>();
            disturbanceZeroButton.onClick.AddListener(ToggleDisturbanceZero1);
            UpdateDisturbanceButtonLabel(0);
        }

        if (disturbance2ZeroButton != null)
        {
            disturbanceZeroButtonLabels[1] = disturbance2ZeroButton.GetComponentInChildren<TMP_Text>();
            disturbance2ZeroButton.onClick.AddListener(ToggleDisturbanceZero2);
            UpdateDisturbanceButtonLabel(1);
        }
    }

    void OnEnable()
    {
        if (hasStarted && udp == null) StartNetwork();
    }

    void StartNetwork()
    {
        if (udp != null || running) return;

        try
        {
            UdpClient receiver = new UdpClient(port);
            udp = receiver;
            commandSender = new UdpClient();
            commandSender.EnableBroadcast = true;
            DiscoveredEsp32Address = "";
            PreferredEsp32Address = esp32Address;
            ConfigureHandshakeTargets();

            lock (receiveStateLock)
            {
                packetReceivedSinceUpdate = false;
                pendingRemoteAddress = "";
                pendingReceiveError = "";
                pendingAcknowledgements.Clear();
            }

            hasReceivedPacket = false;
            connectedAddress = "";
            discoveryLogWritten = false;
            running = true;
            receiveThread = new Thread(() => ReceiveLoop(receiver)) { IsBackground = true };
            receiveThread.Start();
            networkStartFailureReported = false;
            Debug.Log("UDP 开始监听端口 " + port);
            SetConnectionState("Waiting for ESP32", true);
            nextHandshakeTime = Time.unscaledTime;
        }
        catch (Exception e)
        {
            StopNetwork();
            nextNetworkRetryTime = Time.unscaledTime + Mathf.Max(0.25f, networkRetrySeconds);
            if (!networkStartFailureReported)
            {
                networkStartFailureReported = true;
                Debug.LogError("Unable to start ESP32 UDP receiver on port " +
                               port + ": " + e.Message +
                               ". Unity will retry automatically.");
            }
        }
    }

    // 后台线程：UdpClient.Receive 会阻塞，不能放主线程
    void ReceiveLoop(UdpClient receiver)
    {
        IPEndPoint remote = new IPEndPoint(IPAddress.Any, 0);
        while (running)
        {
            try
            {
                byte[] data = receiver.Receive(ref remote);
                string msg = Encoding.UTF8.GetString(data);
                if (Parse(msg, out CommandAcknowledgement acknowledgement))
                {
                    lock (receiveStateLock)
                    {
                        packetReceivedSinceUpdate = true;
                        pendingRemoteAddress = remote.Address.ToString();
                        if (acknowledgement != null)
                        {
                            acknowledgement.remoteAddress = pendingRemoteAddress;
                            pendingAcknowledgements.Enqueue(acknowledgement);
                        }
                    }
                }
            }
            catch (System.Exception e)
            {
                if (running)
                {
                    lock (receiveStateLock)
                    {
                        pendingReceiveError = e.Message;
                    }
                }
            }
        }
    }

    // 解析 "dist:153,light:512,disturb:0.65"，逗号分隔、冒号分键值
    bool Parse(string msg, out CommandAcknowledgement acknowledgement)
    {
        acknowledgement = null;
        bool parsedTelemetry = false;
        string messageType = "";
        string ackId = "";
        string ackStatus = "";
        string ackAction = "";

        foreach (string part in msg.Split(','))
        {
            string[] kv = part.Split(new[] { ':' }, 2);
            if (kv.Length != 2) continue;
            string key = kv[0].Trim();
            string rawValue = kv[1].Trim();

            if (key == "type")
            {
                messageType = rawValue;
            }
            else if (key == "id")
            {
                ackId = rawValue;
            }
            else if (key == "status")
            {
                ackStatus = rawValue;
            }
            else if (key == "action")
            {
                ackAction = rawValue;
            }
            else if (key == "dist" && int.TryParse(rawValue, out int distVal))
            {
                distance = distVal;
                parsedTelemetry = true;
            }
            else if (key == "dist1" && int.TryParse(rawValue, out int dist1Val))
            {
                distance1 = dist1Val;
                parsedTelemetry = true;
            }
            else if (key == "dist2" && int.TryParse(rawValue, out int dist2Val))
            {
                distance2 = dist2Val;
                parsedTelemetry = true;
            }
            else if (key == "movingEnergy1" && int.TryParse(rawValue, out int energy1Val))
            {
                movingEnergy1 = energy1Val;
                parsedTelemetry = true;
            }
            else if (key == "movingEnergy2" && int.TryParse(rawValue, out int energy2Val))
            {
                movingEnergy2 = energy2Val;
                parsedTelemetry = true;
            }
            else if (key == "light" && int.TryParse(rawValue, out int lightVal))
            {
                lightValue = lightVal;
                parsedTelemetry = true;
            }
            else if (key == "light1" && int.TryParse(rawValue, out int light1Val))
            {
                light1 = light1Val;
                parsedTelemetry = true;
            }
            else if (key == "light2" && int.TryParse(rawValue, out int light2Val))
            {
                light2 = light2Val;
                parsedTelemetry = true;
            }
            else if (key == "disturb" && float.TryParse(rawValue, out float disturbVal))
            {
                disturbance = disturbVal;
                parsedTelemetry = true;
            }
            else if (key == "disturb1" && float.TryParse(rawValue, out float disturb1Val))
            {
                disturbance1 = disturb1Val;
                parsedTelemetry = true;
            }
            else if (key == "disturb2" && float.TryParse(rawValue, out float disturb2Val))
            {
                disturbance2 = disturb2Val;
                parsedTelemetry = true;
            }
            else if (key == "state")
            {
                state = rawValue;
                parsedTelemetry = true;
            }
            else if (key == "target")
            {
                target = rawValue;
                parsedTelemetry = true;
            }
            else if (key == "target1")
            {
                target1 = rawValue;
                parsedTelemetry = true;
            }
            else if (key == "target2")
            {
                target2 = rawValue;
                parsedTelemetry = true;
            }
            else if (key == "radarLink")
            {
                radarLink = rawValue;
                parsedTelemetry = true;
            }
            else if (key == "radar1Link")
            {
                radar1Link = rawValue;
                parsedTelemetry = true;
            }
            else if (key == "radar2Link")
            {
                radar2Link = rawValue;
                parsedTelemetry = true;
            }
            else if (key == "disturbanceOverride")
            {
                disturbanceOverride = rawValue;
                parsedTelemetry = true;
            }
            else if (key == "lightOverride1")
            {
                lightOverride1 = rawValue;
                parsedTelemetry = true;
            }
            else if (key == "lightOverride2")
            {
                lightOverride2 = rawValue;
                parsedTelemetry = true;
            }
            else if (key == "disturbanceOverride1")
            {
                disturbanceOverride1 = rawValue;
                parsedTelemetry = true;
            }
            else if (key == "disturbanceOverride2")
            {
                disturbanceOverride2 = rawValue;
                parsedTelemetry = true;
            }
        }

        bool parsedAcknowledgement = messageType == "ack" && ackStatus.Length > 0;
        if (parsedAcknowledgement)
        {
            acknowledgement = new CommandAcknowledgement
            {
                id = ackId,
                status = ackStatus,
                action = ackAction
            };
        }

        return parsedTelemetry || parsedAcknowledgement;
    }

    void Update()
    {
        if (udp == null)
        {
            if (Time.unscaledTime >= nextNetworkRetryTime)
                StartNetwork();
            if (udp == null) return;
        }

        UpdateConnectionFeedback();
        ProcessCommandAcknowledgements();
        UpdatePendingDisturbanceCommands();
        UpdateRadarLinkFeedback();

        if (lightValue < 0 && disturbance < 0f) return; // 还没收到数据

        float autoCityVolume = AutoCityVolume();
        float autoNatureVolume = 1f - autoCityVolume;

        float natureTarget = ApplyOverride(autoNatureVolume, appliedNatureMode);
        float cityTarget = ApplyOverride(autoCityVolume, appliedCityMode);

        if (appliedBgmMode == OverrideMode.ForceOff)
        {
            natureTarget = 0f;
            cityTarget = 0f;
        }
        else if (appliedBgmMode == OverrideMode.ForceOn)
        {
            natureTarget = ApplyOverride(1f, appliedNatureMode);
            cityTarget = ApplyOverride(1f, appliedCityMode);
        }

        float step = Time.deltaTime / fadeSeconds;
        natureSource.volume = Mathf.MoveTowards(natureSource.volume, natureTarget, step);
        citySource.volume = Mathf.MoveTowards(citySource.volume, cityTarget, step);

        UpdatePlaybackState(natureSource, natureTarget);
        UpdatePlaybackState(citySource, cityTarget);
    }

    void UpdateRadarLinkFeedback()
    {
        ReportRadarLink("ESP32 radar link", radarLink, ref reportedRadarLink);
        ReportRadarLink("ESP32 radar 1 link", radar1Link, ref reportedRadar1Link);
        ReportRadarLink("ESP32 radar 2 link", radar2Link, ref reportedRadar2Link);
    }

    void ReportRadarLink(string label, string currentValue, ref string reportedValue)
    {
        if (string.IsNullOrEmpty(currentValue) || currentValue == reportedValue)
            return;

        reportedValue = currentValue;
        if (currentValue == "ok")
            Debug.Log(label + ": OK");
        else
            Debug.LogWarning(label + ": NO DATA");
    }

    void UpdateConnectionFeedback()
    {
        bool receivedPacket;
        string remoteAddress;
        string receiveError;

        lock (receiveStateLock)
        {
            receivedPacket = packetReceivedSinceUpdate;
            remoteAddress = pendingRemoteAddress;
            receiveError = pendingReceiveError;
            packetReceivedSinceUpdate = false;
            pendingReceiveError = "";
        }

        if (receiveError.Length > 0)
            Debug.LogWarning("UDP 接收异常: " + receiveError);

        if (receivedPacket)
        {
            hasReceivedPacket = true;
            connectedAddress = remoteAddress;
            DiscoveredEsp32Address = remoteAddress;
            PreferredEsp32Address = remoteAddress;
            esp32Address = remoteAddress;
            lastPacketTime = Time.unscaledTime;
            nextHandshakeTime = Time.unscaledTime + handshakeIntervalSeconds;
            SetConnectionState("Connected - " + connectedAddress);
        }
        else if (hasReceivedPacket && Time.unscaledTime - lastPacketTime > disconnectTimeoutSeconds)
        {
            SetConnectionState("Disconnected");
        }

        bool needsHandshake = !hasReceivedPacket ||
                              Time.unscaledTime - lastPacketTime > disconnectTimeoutSeconds;
        if (needsHandshake && Time.unscaledTime >= nextHandshakeTime)
        {
            SendHandshake();
            nextHandshakeTime = Time.unscaledTime + handshakeIntervalSeconds;
        }
    }

    void ConfigureHandshakeTargets()
    {
        if (handshakeTargets == null)
            handshakeTargets = new List<string>();
        else
            handshakeTargets.Clear();

        AddHandshakeTarget(esp32Address);

        try
        {
            foreach (NetworkInterface networkInterface in NetworkInterface.GetAllNetworkInterfaces())
            {
                if (networkInterface.OperationalStatus != OperationalStatus.Up) continue;
                if (networkInterface.NetworkInterfaceType == NetworkInterfaceType.Loopback) continue;

                IPInterfaceProperties properties = networkInterface.GetIPProperties();
                bool hasIpv4Gateway = false;
                foreach (GatewayIPAddressInformation gateway in properties.GatewayAddresses)
                {
                    if (gateway.Address.AddressFamily == AddressFamily.InterNetwork)
                    {
                        hasIpv4Gateway = true;
                        break;
                    }
                }
                if (!hasIpv4Gateway) continue;

                foreach (UnicastIPAddressInformation addressInfo in properties.UnicastAddresses)
                {
                    if (addressInfo.Address.AddressFamily != AddressFamily.InterNetwork) continue;
                    if (addressInfo.IPv4Mask == null) continue;

                    uint localIp = AddressToUInt(addressInfo.Address);
                    uint mask = AddressToUInt(addressInfo.IPv4Mask);
                    uint hostMask = ~mask;
                    uint network = localIp & mask;
                    string directedBroadcast = UIntToAddress(network | hostMask).ToString();
                    esp32Address = directedBroadcast;
                    PreferredEsp32Address = directedBroadcast;
                    AddHandshakeTarget(directedBroadcast);

                    // iPhone 热点通常是 /28；小子网内同时用单播探测，避免热点屏蔽广播。
                    if (hostMask >= 2 && hostMask <= 63)
                    {
                        for (uint host = 1; host < hostMask; host++)
                        {
                            uint candidate = network | host;
                            if (candidate != localIp)
                                AddHandshakeTarget(UIntToAddress(candidate).ToString());
                        }
                    }

                    Debug.Log("UDP discovery network: " + addressInfo.Address +
                              ", broadcast " + directedBroadcast);
                    return;
                }
            }
        }
        catch (Exception e)
        {
            Debug.LogWarning("Unable to inspect local network: " + e.Message);
        }
    }

    void AddHandshakeTarget(string address)
    {
        if (string.IsNullOrWhiteSpace(address)) return;
        if (handshakeTargets == null) handshakeTargets = new List<string>();
        if (!handshakeTargets.Contains(address)) handshakeTargets.Add(address);
    }

    static uint AddressToUInt(IPAddress address)
    {
        byte[] bytes = address.GetAddressBytes();
        return ((uint)bytes[0] << 24) |
               ((uint)bytes[1] << 16) |
               ((uint)bytes[2] << 8) |
               bytes[3];
    }

    static IPAddress UIntToAddress(uint value)
    {
        return new IPAddress(new[]
        {
            (byte)(value >> 24),
            (byte)(value >> 16),
            (byte)(value >> 8),
            (byte)value
        });
    }

    void SendHandshake()
    {
        // Unity 热重载可能保留组件状态，但不会重新运行普通字段初始化。
        if (handshakeTargets == null || handshakeTargets.Count == 0)
            ConfigureHandshakeTargets();

        string commandId = Guid.NewGuid().ToString("N").Substring(0, 8);
        byte[] data = Encoding.UTF8.GetBytes("cmd:ping,id:" + commandId);

        if (DiscoveredEsp32Address.Length > 0)
        {
            TrySend(data, DiscoveredEsp32Address, false);
            return;
        }

        foreach (string targetAddress in handshakeTargets)
            TrySend(data, targetAddress, false);

        if (!discoveryLogWritten)
        {
            discoveryLogWritten = true;
            Debug.Log("Searching for ESP32 on " + handshakeTargets.Count + " UDP targets");
        }
    }

    bool TrySend(byte[] data, string targetAddress, bool logFailure)
    {
        if (commandSender == null)
        {
            if (logFailure)
                Debug.LogWarning("UDP sender is not ready; waiting for receiver port " + port + ".");
            return false;
        }

        try
        {
            commandSender.Send(data, data.Length, targetAddress, esp32CommandPort);
            return true;
        }
        catch (Exception e)
        {
            if (logFailure)
                Debug.LogWarning("UDP send failed to " + targetAddress + ": " + e.Message);
            return false;
        }
    }

    void ProcessCommandAcknowledgements()
    {
        while (true)
        {
            CommandAcknowledgement acknowledgement;
            lock (receiveStateLock)
            {
                if (pendingAcknowledgements.Count == 0) break;
                acknowledgement = pendingAcknowledgements.Dequeue();
            }

            bool accepted = acknowledgement.status == "ok";

            for (int groupIndex = 0; groupIndex < 2; groupIndex++)
            {
                if (acknowledgement.id != pendingDisturbanceCommandIds[groupIndex])
                    continue;

                if (accepted)
                {
                    string expectedPrefix = "disturbance_" + (groupIndex + 1) + "_";
                    if (acknowledgement.action.StartsWith(expectedPrefix))
                        forceDisturbanceZero[groupIndex] =
                            acknowledgement.action == expectedPrefix + "force_zero";

                    if (forceDisturbanceZero[groupIndex])
                    {
                        if (groupIndex == 0) disturbance1 = 0f;
                        else disturbance2 = 0f;
                        disturbance = Mathf.Max(disturbance1, disturbance2);
                    }
                }

                pendingDisturbanceCommandIds[groupIndex] = "";
                Button button = GetDisturbanceButton(groupIndex);
                if (button != null) button.interactable = true;
                UpdateDisturbanceButtonLabel(groupIndex);
            }

            if (acknowledgement.action == "ping") continue;

            string message = "ESP32 ACK [" + acknowledgement.id + "] " +
                             acknowledgement.status.ToUpperInvariant() + " - " +
                             acknowledgement.action + " - " +
                             acknowledgement.remoteAddress;
            if (accepted) Debug.Log(message);
            else Debug.LogWarning(message);
        }
    }

    void SetConnectionState(string value, bool force = false)
    {
        if (!force && connectionState == value) return;

        connectionState = value;
        Debug.Log("ESP32 connection: " + value);
    }

    void SetupOverrideDropdown(TMP_Dropdown dropdown)
    {
        if (dropdown == null) return;

        dropdown.options.Clear();
        dropdown.options.Add(new TMP_Dropdown.OptionData("Auto"));
        dropdown.options.Add(new TMP_Dropdown.OptionData("Force On"));
        dropdown.options.Add(new TMP_Dropdown.OptionData("Force Off"));
        dropdown.value = 0;
        dropdown.RefreshShownValue();
    }

    OverrideMode ReadOverrideMode(TMP_Dropdown dropdown)
    {
        if (dropdown == null) return OverrideMode.Auto;

        if (dropdown.value == 1) return OverrideMode.ForceOn;
        if (dropdown.value == 2) return OverrideMode.ForceOff;
        return OverrideMode.Auto;
    }

    float AutoCityVolume()
    {
        if (disturbance >= 0f)
            return Mathf.Pow(Mathf.Clamp01(disturbance), 0.70f);

        return (lightValue >= lightThreshold) ? 1f : 0f;
    }

    float ApplyOverride(float autoVolume, OverrideMode mode)
    {
        if (mode == OverrideMode.ForceOn) return 1f;
        if (mode == OverrideMode.ForceOff) return 0f;
        return Mathf.Clamp01(autoVolume);
    }

    void UpdatePlaybackState(AudioSource source, float targetVolume)
    {
        if (source == null) return;

        if (targetVolume > 0f && !source.isPlaying)
            source.UnPause();

        if (targetVolume == 0f && source.volume <= 0f && source.isPlaying)
            source.Pause();
    }

    public void ApplyOverrideSettings()
    {
        appliedBgmMode = ReadOverrideMode(bgmSystemDropdown);
        appliedNatureMode = ReadOverrideMode(natureSoundDropdown);
        appliedCityMode = ReadOverrideMode(cityNoiseDropdown);
        appliedLightModes[0] = ReadOverrideMode(lightSensorDropdown);
        appliedLightModes[1] = ReadOverrideMode(lightSensor2Dropdown);

        SendLightOverrideCommand(0, appliedLightModes[0]);
        SendLightOverrideCommand(1, appliedLightModes[1]);

        Debug.Log(
            "Applied override settings: BGM=" + appliedBgmMode +
            ", Nature=" + appliedNatureMode +
            ", City=" + appliedCityMode +
            ", Light1=" + appliedLightModes[0] +
            ", Light2=" + appliedLightModes[1]);
    }

    void SendLightOverrideCommand(int groupIndex, OverrideMode mode)
    {
        string value = "auto";
        if (mode == OverrideMode.ForceOn) value = "force_on";
        else if (mode == OverrideMode.ForceOff) value = "force_off";

        int groupNumber = groupIndex + 1;
        SendUdpCommand("light" + groupNumber + ":" + value,
                       "light sensor " + groupNumber + " command");
    }

    void ToggleDisturbanceZero1()
    {
        ToggleDisturbanceZero(0);
    }

    void ToggleDisturbanceZero2()
    {
        ToggleDisturbanceZero(1);
    }

    void ToggleDisturbanceZero(int groupIndex)
    {
        if (pendingDisturbanceCommandIds[groupIndex].Length > 0) return;

        bool requestForceZero = !forceDisturbanceZero[groupIndex];
        string value = requestForceZero ? "force_zero" : "auto";
        int groupNumber = groupIndex + 1;
        pendingDisturbanceCommandIds[groupIndex] = SendUdpCommand(
            "disturbance" + groupNumber + ":" + value,
            "disturbance " + groupNumber + " override command");

        if (pendingDisturbanceCommandIds[groupIndex].Length > 0)
        {
            pendingDisturbanceCommandTimes[groupIndex] = Time.unscaledTime;
            Button button = GetDisturbanceButton(groupIndex);
            if (button != null) button.interactable = false;
            if (disturbanceZeroButtonLabels[groupIndex] != null)
                disturbanceZeroButtonLabels[groupIndex].text = "Waiting for ESP32...";
        }
    }

    void UpdatePendingDisturbanceCommands()
    {
        for (int groupIndex = 0; groupIndex < 2; groupIndex++)
        {
            if (pendingDisturbanceCommandIds[groupIndex].Length == 0) continue;
            if (Time.unscaledTime - pendingDisturbanceCommandTimes[groupIndex] <
                CommandAckTimeoutSeconds) continue;

            Debug.LogWarning("No ESP32 ACK for disturbance " + (groupIndex + 1) +
                             " command [" + pendingDisturbanceCommandIds[groupIndex] + "]");
            pendingDisturbanceCommandIds[groupIndex] = "";
            Button button = GetDisturbanceButton(groupIndex);
            if (button != null) button.interactable = true;
            UpdateDisturbanceButtonLabel(groupIndex);
        }
    }

    string SendUdpCommand(string command, string description, bool logSend = true)
    {
        string commandId = Guid.NewGuid().ToString("N").Substring(0, 8);
        string payload = command + ",id:" + commandId;
        byte[] data = Encoding.UTF8.GetBytes(payload);

        try
        {
            string targetAddress = DiscoveredEsp32Address.Length > 0
                ? DiscoveredEsp32Address
                : esp32Address;
            if (!TrySend(data, targetAddress, true)) return "";
            if (logSend)
                Debug.Log("Sent " + description + " [" + commandId + "] to " +
                          targetAddress + ": " + command);
            return commandId;
        }
        catch (Exception e)
        {
            if (logSend)
                Debug.LogWarning("Failed to send " + description + ": " + e.Message);
            return "";
        }
    }

    Button GetDisturbanceButton(int groupIndex)
    {
        return groupIndex == 0 ? disturbanceZeroButton : disturbance2ZeroButton;
    }

    void UpdateDisturbanceButtonLabel(int groupIndex)
    {
        TMP_Text label = disturbanceZeroButtonLabels[groupIndex];
        if (label != null)
        {
            label.text = forceDisturbanceZero[groupIndex]
                ? "Resume Disturbance " + (groupIndex + 1) + " Auto"
                : "Force Disturbance " + (groupIndex + 1) + " to 0";
        }
    }

    void StopNetwork()
    {
        running = false;

        UdpClient receiver = udp;
        UdpClient sender = commandSender;
        Thread thread = receiveThread;
        udp = null;
        commandSender = null;
        receiveThread = null;

        receiver?.Close();
        sender?.Close();
        if (thread != null && thread.IsAlive && thread != Thread.CurrentThread)
            thread.Join(1000);
    }

    void OnDisable()
    {
        StopNetwork();
    }

    void OnDestroy()
    {
        if (applySettingsButton != null)
            applySettingsButton.onClick.RemoveListener(ApplyOverrideSettings);
        if (disturbanceZeroButton != null)
            disturbanceZeroButton.onClick.RemoveListener(ToggleDisturbanceZero1);
        if (disturbance2ZeroButton != null)
            disturbance2ZeroButton.onClick.RemoveListener(ToggleDisturbanceZero2);

        StopNetwork();
        if (activeInstance == this) activeInstance = null;
    }

    void OnApplicationQuit()
    {
        StopNetwork();
    }
}
