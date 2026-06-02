#pragma once
#include <string>
#include <vector>
#include <cstdint>

enum class DeviceStatus {
    Found,
    Connecting,
    Loading,
    Online,
    Offline
};

inline const char* DeviceStatusStr(DeviceStatus s) {
    switch (s) {
        case DeviceStatus::Found:      return "Found";
        case DeviceStatus::Connecting: return "Connecting";
        case DeviceStatus::Loading:    return "Loading...";
        case DeviceStatus::Online:     return "Online";
        case DeviceStatus::Offline:    return "Offline";
        default:                       return "Unknown";
    }
}

struct PdIdentity {
    uint32_t vendorCode;
    uint8_t  model;
    uint8_t  version;
    uint32_t serialNumber;
    uint32_t firmwareVersion;
};

struct PdCaps {
    int  numInputs;
    int  numOutputs;
    int  numLeds;
    int  numBuzzers;
    bool supportsSecureChannel;
    bool supportsFileTransfer;
    bool supportsText;
};

struct DeviceInfo {
    int          address;
    int          baudRate;
    DeviceStatus status;
    int          pdIndex;

    PdIdentity   identity;
    PdCaps       pdCapabilities;
    bool         identityLoaded;
    bool         capsLoaded;

    std::string firmwareStr;
    std::string vendorStr;

    std::vector<bool> outputState;
    std::vector<bool> inputState;

    bool        isUpdatingFirmware;
    int         fwUpdateProgress;
    std::string fwUpdateStatus;

    int         connectingTicks;  // grace-period counter: suppress early Offline flicker

    DeviceInfo()
        : address(0), baudRate(9600), status(DeviceStatus::Found), pdIndex(-1)
        , identity{0}, pdCapabilities{0}, identityLoaded(false), capsLoaded(false)
        , isUpdatingFirmware(false), fwUpdateProgress(0), connectingTicks(0)
    {}
};

struct ScanProgress {
    int              currentAddress;
    int              fromAddress;
    int              toAddress;
    std::vector<int> foundAddresses;
};

struct OsdpEvent {
    int         address;
    std::string type;
    std::string data;
    std::string timestamp;
};
