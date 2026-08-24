/*
  SwarmSyncControlUI.cs
  Unity side: connect existing UI controls to ESP32 swarm sync commands.

  Required UI:
    TMP Dropdown: All Interactive / Swarm 1 / Swarm 2
    Button: Start Sync
    Button: Stop Sync

  UDP commands sent to ESP32:
    swarm:all,cmd:sync_start
    swarm:1,cmd:sync_stop

  ESP32 command port:
    4211
*/

using UnityEngine;
using TMPro;
using UnityEngine.UI;
using System.Net.Sockets;
using System.Text;
using System;

public class SwarmSyncControlUI : MonoBehaviour
{
    [Header("ESP32 UDP")]
    public string esp32Address = "255.255.255.255";
    public int esp32CommandPort = 4211;

    [Header("UI References")]
    public TMP_Dropdown swarmDropdown;
    public Button startSyncButton;
    public Button stopSyncButton;
    public TMP_Text statusText;

    private UdpClient sender;
    private GameObject generatedBackgroundCamera;

    void Start()
    {
        EnsureBackgroundCamera();

        sender = new UdpClient();
        sender.EnableBroadcast = true;

        SetupDropdownOptions();

        if (startSyncButton != null)
            startSyncButton.onClick.AddListener(() => SendSyncCommand(true));

        if (stopSyncButton != null)
            stopSyncButton.onClick.AddListener(() => SendSyncCommand(false));

        UpdateStatus("Ready");
    }

    void EnsureBackgroundCamera()
    {
        if (Camera.allCamerasCount > 0)
            return;

        generatedBackgroundCamera = new GameObject("UI Background Camera");
        Camera backgroundCamera = generatedBackgroundCamera.AddComponent<Camera>();
        backgroundCamera.clearFlags = CameraClearFlags.SolidColor;
        backgroundCamera.backgroundColor = Color.black;
        backgroundCamera.cullingMask = 0;
        backgroundCamera.depth = -100;
        backgroundCamera.allowHDR = false;
        backgroundCamera.allowMSAA = false;
    }

    void SetupDropdownOptions()
    {
        if (swarmDropdown == null)
        {
            Debug.LogWarning("SwarmSyncControlUI: swarmDropdown is not assigned.");
            return;
        }

        swarmDropdown.options.Clear();
        swarmDropdown.options.Add(new TMP_Dropdown.OptionData("All Interactive"));
        swarmDropdown.options.Add(new TMP_Dropdown.OptionData("Swarm 1"));
        swarmDropdown.options.Add(new TMP_Dropdown.OptionData("Swarm 2"));
        swarmDropdown.value = 0;
        swarmDropdown.RefreshShownValue();
    }

    string SelectedSwarmValue()
    {
        if (swarmDropdown == null || swarmDropdown.value == 0)
            return "all";

        return swarmDropdown.value.ToString();
    }

    void SendSyncCommand(bool startSync)
    {
        string swarm = SelectedSwarmValue();
        string command = "swarm:" + swarm + ",cmd:" + (startSync ? "sync_start" : "sync_stop");
        string commandId = Guid.NewGuid().ToString("N").Substring(0, 8);
        string payload = command + ",id:" + commandId;
        byte[] data = Encoding.UTF8.GetBytes(payload);

        try
        {
            string targetAddress = Esp32UdpReceiver.DiscoveredEsp32Address.Length > 0
                ? Esp32UdpReceiver.DiscoveredEsp32Address
                : Esp32UdpReceiver.PreferredEsp32Address;
            sender.Send(data, data.Length, targetAddress, esp32CommandPort);
            Debug.Log("Sent swarm sync command [" + commandId + "] to " +
                      targetAddress + ": " + command);
            UpdateStatus("Sent [" + commandId + "]: " + command);
        }
        catch (Exception e)
        {
            Debug.LogWarning("Failed to send swarm sync command: " + e.Message);
            UpdateStatus("Send failed");
        }
    }

    void UpdateStatus(string message)
    {
        if (statusText != null)
            statusText.text = message;
    }

    void OnDestroy()
    {
        sender?.Close();

        if (generatedBackgroundCamera != null)
            Destroy(generatedBackgroundCamera);
    }
}
