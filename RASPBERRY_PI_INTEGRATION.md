# Tích hợp OSDP lên Raspberry Pi 4

## Phân tích code hiện tại

| Component | Tái sử dụng | Cần sửa |
|------------|-------------|---------|
| **OsdpManager** | ✅ 100% | Chỉ cần compile cho Linux |
| **DeviceInfo.h** | ✅ 100% | Platform-independent |
| **FileLogger** | ✅ 90% | Đường dẫn file |
| **SerialChannel** | ❌ 0% | Windows-only → cần rewrite |
| **OsdpUI** | ❌ 0% | Windows Forms → cần UI mới |

---

## Lộ trình tích hợp

### Option 1: Web UI (Recommended)

```
┌─────────────────────────────────────────────────────────────┐
│  Frontend (HTML/JS)  ←→  Backend (Python/C++)  ←→  OsdpCore │
│      Browser              Flask/Node            Serial Port  │
└─────────────────────────────────────────────────────────────┘
```

**Ưu điểm:**
- Multi-platform (desktop/điện thoại)
- Không cần cài đặt client app
- Dễ maintain và update

---

### Option 2: Qt/C++ Application

```
┌─────────────────────────────────────────────────────────────┐
│           Qt GUI (Cross-platform)                           │
│                      ↓                                      │
│           OsdpCore (C++) → Linux Serial                     │
└─────────────────────────────────────────────────────────────┘
```

**Ưu điểm:**
- Native performance
- Offline operation
- Consistent UI

---

### Option 3: Python Wrapper

```
┌─────────────────────────────────────────────────────────────┐
│   Python Script/GUI  ←→  pybind11 Binding  ←→  OsdpCore   │
└─────────────────────────────────────────────────────────────┘
```

**Ưu điểm:**
- Nhanh phát triển
- Dễ debug
- Rich ecosystem (Flask, FastAPI, etc.)

---

## Code cần thay đổi

### 1. SerialChannel cho Linux

**File:** `SerialChannel_linux.cpp`

```cpp
#include <fcntl.h>
#include <termios.h>
#include <unistd.h>
#include <string>
#include <vector>
#include <cstdint>

class SerialChannel {
    int m_fd = -1;
    int m_baudRate = 9600;
    std::string m_portName;

    speed_t BaudRateConst(int baud) const {
        switch(baud) {
            case 9600:    return B9600;
            case 19200:   return B19200;
            case 38400:   return B38400;
            case 57600:   return B57600;
            case 115200:  return B115200;
            default:      return B9600;
        }
    }

public:
    SerialChannel() : m_fd(-1), m_baudRate(9600) {}
    ~SerialChannel() { Close(); }

    bool Open(const std::string& portName, int baudRate) {
        m_portName = portName;
        m_baudRate = baudRate;

        m_fd = open(portName.c_str(), O_RDWR | O_NOCTTY | O_NDELAY);
        if (m_fd < 0) return false;

        struct termios tty;
        if (tcgetattr(m_fd, &tty) != 0) return false;

        // Set baud rate
        speed_t speed = BaudRateConst(baudRate);
        cfsetospeed(&tty, speed);
        cfsetispeed(&tty, speed);

        // 8N1 mode
        tty.c_cflag &= ~PARENB;   // No parity
        tty.c_cflag &= ~CSTOPB;   // 1 stop bit
        tty.c_cflag &= ~CSIZE;
        tty.c_cflag |= CS8;       // 8 data bits
        tty.c_cflag |= CREAD | CLOCAL;

        // Disable hardware flow control
        tty.c_cflag &= ~CRTSCTS;

        // Raw mode
        tty.c_lflag &= ~(ICANON | ECHO | ECHOE | ISIG);
        tty.c_oflag &= ~OPOST;

        // Disable software flow control
        tty.c_iflag &= ~(IXON | IXOFF | IXANY);

        // Set read timeouts
        tty.c_cc[VTIME] = 1;   // 0.1秒 timeout
        tty.c_cc[VMIN]  = 0;   // Non-blocking read

        if (tcsetattr(m_fd, TCSANOW, &tty) != 0) {
            close(m_fd);
            m_fd = -1;
            return false;
        }

        // Flush buffers
        tcflush(m_fd, TCIOFLUSH);

        return true;
    }

    void Close() {
        if (m_fd >= 0) {
            close(m_fd);
            m_fd = -1;
        }
    }

    bool IsOpen() const { return m_fd >= 0; }
    int GetBaudRate() const { return m_baudRate; }

    int Send(uint8_t* buf, int len) {
        if (m_fd < 0) return -1;
        return write(m_fd, buf, len);
    }

    int Recv(uint8_t* buf, int maxLen) {
        if (m_fd < 0) return -1;
        return read(m_fd, buf, maxLen);
    }

    void Flush() {
        if (m_fd >= 0) tcflush(m_fd, TCIOFLUSH);
    }

    static std::vector<std::string> ListPorts() {
        std::vector<std::string> ports;

        // Scan common serial ports on Linux
        const char* prefixes[] = {"/dev/ttyUSB", "/dev/ttyACM", "/dev/ttyS", "/dev/serial"};

        for (const char* prefix : prefixes) {
            for (int i = 0; i < 10; i++) {
                std::string port = std::string(prefix) + std::to_string(i);
                if (access(port.c_str(), F_OK | R_OK | W_OK) == 0) {
                    ports.push_back(port);
                }
            }
        }

        return ports;
    }
};
```

---

### 2. CMakeLists.txt thay vì .vcxproj

**File:** `CMakeLists.txt`

```cmake
cmake_minimum_required(VERSION 3.15)
project(OsdpCore VERSION 1.0)

# C++ Standard
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Find libosdp
find_package(PkgConfig REQUIRED)
pkg_check_modules(LIBOSDP REQUIRED libosdp)

message(STATUS "libosdp include: ${LIBOSDP_INCLUDE_DIRS}")
message(STATUS "libosdp libraries: ${LIBOSDP_LIBRARIES}")

# Sources
set(OSDPCORE_SOURCES
    OsdpManager.cpp
    SerialChannel_linux.cpp
    FileLogger.cpp
    pch.cpp
)

set(OSDPCORE_HEADERS
    DeviceInfo.h
    OsdpManager.h
    SerialChannel.h
    FileLogger.h
    pch.h
)

# Create static library
add_library(osdpcore STATIC ${OSDPCORE_SOURCES})

target_include_directories(osdpcore PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${LIBOSDP_INCLUDE_DIRS}
)

target_link_libraries(osdpcore PRIVATE
    ${LIBOSDP_LIBRARIES}
)

# Compile definitions
target_compile_definitions(osdpcore PRIVATE
    OSDP_STATIC_DEFINE
)

# Platform-specific settings
if(UNIX AND NOT APPLE)
    target_compile_definitions(osdpcore PRIVATE
        LINUX=1
    )
    target_link_libraries(osdpcore PRIVATE
        pthread
    )
endif()

# Install
install(TARGETS osdpcore
    ARCHIVE DESTINATION lib
    LIBRARY DESTINATION lib
)

install(FILES ${OSDPCORE_HEADERS}
    DESTINATION include/osdpcore
)
```

---

### 3. Python Backend (Flask)

**File:** `osdp_server.py`

```python
#!/usr/bin/env python3
"""
OSDP Web Server - Raspberry Pi
Flask backend communicating with OsdpCore C++ library via CFFI
"""
from flask import Flask, jsonify, request, render_template
from flask_cors import CORS
import ctypes
import threading
import queue

app = Flask(__name__)
CORS(app)

# Load OsdpCore library
try:
    osdp_lib = ctypes.CDLL('./libosdpcore.so')
except:
    osdp_lib = ctypes.CDLL('/usr/local/lib/libosdpcore.so')

# Define C function signatures
osdp_lib.OsdpManager_new.restype = ctypes.c_void_p
osdp_lib.OsdpManager_OpenPort.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_int]
osdp_lib.OsdpManager_OpenPort.restype = ctypes.c_bool
osdp_lib.OsdpManager_StartScan.argtypes = [ctypes.c_void_p, ctypes.c_int, ctypes.c_int]
osdp_lib.OsdpManager_ConnectDevices.argtypes = [ctypes.c_void_p]
osdp_lib.OsdpManager_ConnectDevices.restype = ctypes.c_bool
osdp_lib.OsdpManager_SendOutput.argtypes = [ctypes.c_void_p, ctypes.c_int, ctypes.c_int, ctypes.c_bool, ctypes.c_uint16]
osdp_lib.OsdpManager_SendOutput.restype = ctypes.c_bool
osdp_lib.OsdpManager_GetDevices.argtypes = [ctypes.c_void_p]

# Create manager instance
mgr = osdp_lib.OsdpManager_new()

# Event queue for callbacks
event_queue = queue.Queue()

@app.route('/')
def index():
    return render_template('index.html')

@app.route('/api/ports')
def list_ports():
    """List available serial ports"""
    ports = osdp_lib.OsdpManager_ListPorts(mgr)
    # Parse and return port list
    return jsonify({"ports": ["/dev/ttyUSB0", "/dev/ttyACM0"]})

@app.route('/api/open', methods=['POST'])
def open_port():
    """Open serial port"""
    data = request.json
    port = data.get('port', '/dev/ttyUSB0')
    baud = data.get('baud', 115200)
    success = osdp_lib.OsdpManager_OpenPort(mgr, port.encode(), baud)
    return jsonify({"success": success})

@app.route('/api/scan', methods=['POST'])
def start_scan():
    """Start device scan"""
    data = request.json
    from_addr = data.get('from', 0)
    to_addr = data.get('to', 7)
    osdp_lib.OsdpManager_StartScan(mgr, from_addr, to_addr)
    return jsonify({"status": "scanning"})

@app.route('/api/devices')
def list_devices():
    """Get list of devices"""
    devices = []
    # Call GetDevices and parse results
    return jsonify({"devices": devices})

@app.route('/api/output', methods=['POST'])
def control_output():
    """Control device output"""
    data = request.json
    addr = data.get('address')
    idx = data.get('index')
    state = data.get('activate', False)
    timer = data.get('timer', 0)

    success = osdp_lib.OsdpManager_SendOutput(
        mgr, addr, idx, state, timer
    )
    return jsonify({"success": success})

@app.route('/api/led', methods=['POST'])
def control_led():
    """Control LED"""
    data = request.json
    addr = data.get('address')
    idx = data.get('index')
    r, g, b = data.get('r', 0), data.get('g', 0), data.get('b', 0)
    blink = data.get('blink', False)

    osdp_lib.OsdpManager_SendLed(mgr, addr, idx, r, g, b, blink)
    return jsonify({"success": True})

@app.route('/api/buzzer', methods=['POST'])
def control_buzzer():
    """Control buzzer"""
    data = request.json
    addr = data.get('address')
    tone = data.get('tone', 1)
    on_ms = data.get('on_ms', 500)
    off_ms = data.get('off_ms', 500)
    count = data.get('count', 3)

    osdp_lib.OsdpManager_SendBuzzer(mgr, addr, tone, on_ms, off_ms, count)
    return jsonify({"success": True})

if __name__ == '__main__':
    app.run(host='0.0.0.0', port=5000, debug=True)
```

---

## Thiết lập Raspberry Pi

### Step 1: Cài đặt dependencies

```bash
# Update system
sudo apt update && sudo apt upgrade -y

# Install build tools
sudo apt install -y build-essential cmake git pkg-config

# Install libosdp dependencies
sudo apt install -y libtool autoconf automake libudev-dev

# (Optional) Python
sudo apt install -y python3 python3-pip python3-dev
pip3 install flask flask-cors cffi

# (Optional) Qt
sudo apt install -y qt5-default qtbase5-dev
```

### Step 2: Compile libosdp

```bash
cd ~
git clone https://github.com/goToMain/libosdp.git
cd libosdp
mkdir build && cd build
cmake -DCMAKE_INSTALL_PREFIX=/usr/local ..
make -j4
sudo make install
sudo ldconfig
```

### Step 3: Compile OsdpCore

```bash
cd ~/OsdpCore
mkdir build && cd build
cmake -DCMAKE_BUILD_TYPE=Release ..
make -j4
sudo make install
sudo ldconfig
```

### Step 4: Run

**Web UI:**
```bash
cd ~/osdp-web
python3 osdp_server.py
# Truy cập: http://<raspberry-pi-ip>:5000
```

**Qt Application:**
```bash
./OsdpManagerQt
```

---

## Serial Port trên RPi

### Cấu hình UART

Nếu dùng GPIO UART (RX/TX):

```bash
# Enable serial
sudo raspi-config
# Interface Options → Serial Port

# Kiểm tra
ls -l /dev/serial*
# /dev/ttyS0  - mini-UART
# /dev/ttyAMA0 - hardware UART (Pi 3+)
```

### USB-to-Serial

```bash
# Kiểm tra USB serial
ls /dev/ttyUSB*
dmesg | grep tty
```

---

## Bảng so sánh lựa chọn

| Option | Ưu điểm | Nhược điểm | Recommended for |
|--------|---------|------------|-----------------|
| **Web UI** | Multi-platform, mobile-friendly, easy deploy | Cần backend service | ✅ RPi headless |
| **Qt/C++** | Native performance, offline | Phải compile ARM | Desktop application |
| **Python CLI** | Nhanh phát triển, dễ debug | Mất performance nếu nặng | Quick testing |

---

## Tóm tắt tái sử dụng code

```
✅ OsdpManager.cpp/h   → Core logic giữ nguyên 100%
✅ DeviceInfo.h        → Data structure giữ nguyên 100%
✅ FileLogger.cpp/h    → Giữ nguyên (chỉ sửa path)
✅ Scan logic          → Giữ nguyên
✅ Command protocol    → Giữ nguyên
❌ SerialChannel       → Rewrite 50% (Linux API)
❌ UI (OsdpUI)         → Mới hoàn toàn
```

---

## Troubleshooting

### Permission denied /dev/ttyUSB0
```bash
sudo usermod -a -G dialout $USER
# Re-login required
```

### libosdp not found
```bash
export LD_LIBRARY_PATH=/usr/local/lib:$LD_LIBRARY_PATH
sudo ldconfig
```

### Serial port not responding
```bash
# Check permissions
ls -l /dev/ttyUSB0

# Test serial
sudo minicom -D /dev/ttyUSB0 -b 115200
```

---

## Resources

- [libosdp GitHub](https://github.com/goToMain/libosdp)
- [OSDP Specification](https://github.com/OpenSecurityExchange/open-osdp)
- [Raspberry Pi Serial Config](https://www.raspberrypi.com/documentation/computers/configuration.html)
