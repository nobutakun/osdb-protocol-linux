# OsdpCore - OSDP Device Manager Library

## Tổng quan

**OsdpCore** là một C++ Static Library dùng để quản lý thiết bị sử dụng giao thức **OSDP** (Open Supervised Device Protocol) - chuẩn giao tiếp với các thiết bị bảo mật như:
- Card reader
- Control panel
- Khóa điện (electric locks)
- Buzzer, LED, Output devices

## Cấu trúc dự án

```
OsdpCore/
├── DeviceInfo.h          # Data structures: DeviceInfo, PdIdentity, PdCaps, OsdpEvent
├── OsdpManager.h/cpp     # Core class: Quản lý thiết bị, scan, connect, commands
├── SerialChannel.h/cpp    # Giao tiếp Serial Port (Windows)
├── FileLogger.h/cpp      # Log debug
├── pch.h/cpp             # Precompiled header
└── OsdpCore.vcxproj      # Visual Studio project
```

## Mối liên hệ giữa các lớp

```
┌─────────────────────────────────────────────────────────────┐
│                      OsdpManager (Main)                      │
│  - Quản lý danh sách thiết bị                                 │
│  - Scan, Connect, Disconnect                                  │
│  - Gửi lệnh: Output, LED, Buzzer, Firmware Update            │
│  - Callback: Status, Event, ScanProgress                      │
└───────────────────┬─────────────────────────────────────────┘
                    │ uses        ┌──────────────────┐
                    ├────────────►│ SerialChannel    │
                    │              │ - Open/Close Port│
                    │              │ - Send/Recv      │
                    └────────────►│ FileLogger       │
                                   └──────────────────┘
                    └──────────────────────────────────────────┐
                    │  contains                                 │
                    ▼                                           ▼
          ┌──────────────────┐                    ┌─────────────────┐
          │   DeviceInfo     │                    │   OsdpEvent     │
          │ - address        │                    │ - type          │
          │ - status         │                    │ - data          │
          │ - PdIdentity     │                    │ - timestamp     │
          └──────────────────┘                    └─────────────────┘
```

## Data Structures

### DeviceStatus
```cpp
enum class DeviceStatus {
    Found,       // Tìm thấy thiết bị
    Connecting,  // Đang kết nối
    Loading,     // Đang load thông tin
    Online,      // Đang hoạt động
    Offline      // Mất kết nối
};
```

### DeviceInfo
```cpp
struct DeviceInfo {
    int          address;           // Address OSDP (1-127)
    int          baudRate;          // Tốc độ baud
    DeviceStatus status;            // Trạng thái hiện tại

    PdIdentity   identity;          // Thông tin định danh
    PdCaps       pdCapabilities;    // Capacities thiết bị

    std::string firmwareStr;       // Firmware version string
    std::string vendorStr;         // Vendor name

    std::vector<bool> outputState; // Trạng thái các output
    std::vector<bool> inputState;  // Trạng thái các input

    bool        isUpdatingFirmware; // Đang update firmware?
    int         fwUpdateProgress;   // Tiến độ update (%)
};
```

### PdIdentity
```cpp
struct PdIdentity {
    uint32_t vendorCode;
    uint8_t  model;
    uint8_t  version;
    uint32_t serialNumber;
    uint32_t firmwareVersion;
};
```

### PdCaps (Capabilities)
```cpp
struct PdCaps {
    int  numInputs;
    int  numOutputs;
    int  numLeds;
    int  numBuzzers;
    bool supportsSecureChannel;
    bool supportsFileTransfer;
    bool supportsText;
};
```

## API Usage

### 1. Khởi tạo & Mở Port
```cpp
OsdpManager manager;

// Liệt kê các port có sẵn
auto ports = manager.ListPorts();

// Mở port serial
manager.OpenPort("COM3", 9600);
```

### 2. Scan thiết bị
```cpp
manager.StartScan(1, 127,
    [](const ScanProgress& p) {
        // Callback progress
        printf("Scanning %d...\n", p.currentAddress);
    },
    []() {
        // Callback khi scan hoàn tất
        printf("Scan complete!\n");
    }
);
```

### 3. Kết nối thiết bị
```cpp
// Lấy danh sách thiết bị đã scan
auto devices = manager.GetDevices();

// Kết nối tất cả
manager.ConnectDevices(devices);
```

### 4. Theo dõi trạng thái
```cpp
manager.SetStatusCallback([](int address, DeviceStatus status) {
    printf("Device %d: %s\n", address, DeviceStatusStr(status));
});

manager.SetEventCallback([](const OsdpEvent& event) {
    printf("Event: %s - %s\n", event.type.c_str(), event.data.c_str());
});
```

### 5. Gửi lệnh điều khiển

#### Output Control
```cpp
// Bật output index 0 (control relay/lock)
manager.SendOutput(address, 0, true, 100); // timer 100ms
```

#### LED Control
```cpp
// LED màu đỏ, không nháy
manager.SendLed(address, 0, 255, 0, 0, false, 0, 0);

// LED xanh lá nháy (500ms on, 500ms off)
manager.SendLed(address, 0, 0, 255, 0, true, 500, 500);
```

#### Buzzer Control
```cpp
// Kêu 3 lần, tone 1, on 100ms, off 100ms
manager.SendBuzzer(address, 1, 100, 100, 3);
```

#### Firmware Update
```cpp
manager.StartFirmwareUpdate(address, "firmware.bin",
    [](int addr, int pct, const std::string& status) {
        printf("FW Update %d: %d%% - %s\n", addr, pct, status.c_str());
    }
);
```

#### Restart Device
```cpp
manager.SendRestart(address);
```

### 6. Đóng kết nối
```cpp
manager.DisconnectAll();
manager.ClosePort();
```

## Đặc điểm kỹ thuật

| Thuộc tính | Giá trị |
|------------|---------|
| Platform | Windows (x64) |
| Compiler | MSVC v142 (VS2019) |
| C++ Standard | C++17 |
| Output Type | Static Library (.lib) |
| Dependency | libosdp |
| Pattern | Pimpl (implementation hiding) |

## Build

Dự án được build bằng Visual Studio 2019+:
1. Mở `OsdpCore.vcxproj`
2. Chọn configuration: Debug/Release, x64
3. Build (F7)

Output: `$(OutDir)OsdpCore.lib`

## Notes

- Sử dụng Pimpl pattern để header tương thích với C++/CLI (/clr)
- Logger ghi vào `<exe_dir>\osdp_debug.log`
- Có grace-period để tránh flicker trạng thái Offline
