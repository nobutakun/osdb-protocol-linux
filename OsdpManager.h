#pragma once
#include "DeviceInfo.h"
#include <vector>
#include <functional>
#include <string>
#include <cstdint>

// Pimpl pattern: <mutex>, <thread>, <osdp.h> are hidden in OsdpManager.cpp.
// This header is safe to include from C++/CLI (/clr) translation units.
class OsdpManager {
public:
    using StatusCallback  = std::function<void(int address, DeviceStatus)>;
    using EventCallback   = std::function<void(const OsdpEvent&)>;
    using ScanProgressCb  = std::function<void(const ScanProgress&)>;
    using ScanCompleteCb  = std::function<void()>;
    using FwProgressCb    = std::function<void(int address, int pct, const std::string& status)>;

    OsdpManager();
    ~OsdpManager();

    // Port
    bool OpenPort(const std::string& portName, int baudRate);
    void ClosePort();
    bool IsPortOpen() const;
    std::vector<std::string> ListPorts();

    // Scan
    void StartScan(int fromAddr, int toAddr,
                   ScanProgressCb progressCb, ScanCompleteCb doneCb);
    void StopScan();
    bool IsScanning() const;

    // Connect / Disconnect
    bool ConnectDevices(const std::vector<DeviceInfo>& devices);
    void DisconnectAll();

    // Commands
    bool SendOutput(int address, int outputIndex, bool activate, uint16_t timerCount = 0);
    bool SendLed(int address, int ledIndex,
                 uint8_t r, uint8_t g, uint8_t b,
                 bool blink, uint16_t onMs, uint16_t offMs);
    bool SendBuzzer(int address, uint8_t tone,
                    uint16_t onMs, uint16_t offMs, uint8_t count);
    bool StartFirmwareUpdate(int address, const std::string& filePath,
                             FwProgressCb progressCb);
    bool SendRestart(int address);

    // Query
    std::vector<DeviceInfo> GetDevices();
    DeviceInfo              GetDevice(int address);

    // Callbacks
    void SetStatusCallback(StatusCallback cb);
    void SetEventCallback(EventCallback   cb);

    struct Impl;  // public forward-declaration required for pimpl (definition is in .cpp)

private:
    void RefreshLoop();
    void ScanLoop(int from, int to, ScanProgressCb, ScanCompleteCb);
    void CheckAndUpdateStatus();
    void LoadDeviceInfo(DeviceInfo& dev);
    void TeardownCtx();

    Impl* m_pImpl;
};
