# Setup OSDP trên Raspberry Pi 4 - Từng bước

## Bước 1: Update hệ thống & cài tools

```bash
sudo apt update && sudo apt upgrade -y
sudo apt install -y build-essential cmake git pkg-config libtool autoconf automake libudev-dev libssl-dev python3 python3-pip python3-venv
```

**Enable serial (nếu dùng GPIO UART):**
```bash
sudo raspi-config
# Interface Options → Serial Port
# - Login shell → No
# - Serial port hardware → Yes
```

---

## Bước 2: Copy source code sang RPi

**Option A: SCP từ Windows**
```powershell
scp -r C:\Users\CAS\Work-Project\OsdpCore pi@192.168.1.xxx:~/OsdpCore
```

**Option B: Git**
```bash
git clone <your-repo-url>
```

---

## Bước 3: Compile libosdp

```bash
cd ~
git clone https://github.com/goToMain/libosdp.git
cd libosdp
mkdir build && cd build
cmake -DCMAKE_INSTALL_PREFIX=/usr/local -DCMAKE_BUILD_TYPE=Release -DOSDP_PD=ON ..
make -j4
sudo make install
sudo ldconfig
```

**Verify:**
```bash
pkg-config --modversion libosdp
```

---

## Bước 4: Tạo SerialChannel cho Linux

**File `OsdpCore/SerialChannel_linux.h`:**
```cpp
#pragma once
#include <string>
#include <vector>
#include <cstdint>

class SerialChannel {
public:
    SerialChannel();
    ~SerialChannel();

    bool Open(const std::string& portName, int baudRate);
    void Close();
    bool IsOpen() const;
    int  GetBaudRate() const;

    int  Send(uint8_t* buf, int len);
    int  Recv(uint8_t* buf, int maxLen);
    void Flush();

    static std::vector<std::string> ListPorts();

private:
    int         m_fd = -1;
    int         m_baudRate = 9600;
    std::string m_portName;
};
```

**File `OsdpCore/SerialChannel_linux.cpp`:**
```cpp
#include "SerialChannel_linux.h"
#include <fcntl.h>
#include <termios.h>
#include <unistd.h>
#include <glob.h>

SerialChannel::SerialChannel() = default;
SerialChannel::~SerialChannel() { Close(); }

static speed_t BaudToConst(int baud) {
    switch(baud) {
        case 9600:    return B9600;
        case 19200:   return B19200;
        case 38400:   return B38400;
        case 57600:   return B57600;
        case 115200:  return B115200;
        default:      return B9600;
    }
}

bool SerialChannel::Open(const std::string& portName, int baudRate) {
    m_portName = portName;
    m_baudRate = baudRate;

    m_fd = open(portName.c_str(), O_RDWR | O_NOCTTY | O_NDELAY);
    if (m_fd < 0) return false;

    struct termios tty;
    if (tcgetattr(m_fd, &tty) != 0) {
        close(m_fd);
        m_fd = -1;
        return false;
    }

    speed_t speed = BaudToConst(baudRate);
    cfsetospeed(&tty, speed);
    cfsetispeed(&tty, speed);

    tty.c_cflag &= ~PARENB;
    tty.c_cflag &= ~CSTOPB;
    tty.c_cflag &= ~CSIZE;
    tty.c_cflag |= CS8 | CREAD | CLOCAL;
    tty.c_cflag &= ~CRTSCTS;

    tty.c_lflag &= ~(ICANON | ECHO | ECHOE | ISIG);
    tty.c_oflag &= ~OPOST;
    tty.c_iflag &= ~(IXON | IXOFF | IXANY);
    tty.c_iflag |= IGNBRK;

    tty.c_cc[VTIME] = 1;
    tty.c_cc[VMIN]  = 0;

    if (tcsetattr(m_fd, TCSANOW, &tty) != 0) {
        close(m_fd);
        m_fd = -1;
        return false;
    }

    tcflush(m_fd, TCIOFLUSH);
    fcntl(m_fd, F_SETFL, 0);
    return true;
}

void SerialChannel::Close() {
    if (m_fd >= 0) {
        close(m_fd);
        m_fd = -1;
    }
}

bool SerialChannel::IsOpen() const { return m_fd >= 0; }
int SerialChannel::GetBaudRate() const { return m_baudRate; }

int SerialChannel::Send(uint8_t* buf, int len) {
    if (m_fd < 0) return -1;
    return write(m_fd, buf, len);
}

int SerialChannel::Recv(uint8_t* buf, int maxLen) {
    if (m_fd < 0) return -1;
    return read(m_fd, buf, maxLen);
}

void SerialChannel::Flush() {
    if (m_fd >= 0) tcflush(m_fd, TCIOFLUSH);
}

std::vector<std::string> SerialChannel::ListPorts() {
    std::vector<std::string> ports;
    glob_t glob_result;

    glob("/dev/ttyUSB*", GLOB_NOSORT, NULL, &glob_result);
    for(size_t i = 0; i < glob_result.gl_pathc; i++)
        ports.push_back(glob_result.gl_pathv[i]);

    glob("/dev/ttyACM*", GLOB_NOSORT, NULL, &glob_result);
    for(size_t i = 0; i < glob_result.gl_pathc; i++)
        ports.push_back(glob_result.gl_pathv[i]);

    if (access("/dev/ttyAMA0", F_OK | R_OK | W_OK) == 0) ports.push_back("/dev/ttyAMA0");
    if (access("/dev/ttyS0", F_OK | R_OK | W_OK) == 0) ports.push_back("/dev/ttyS0");

    globfree(&glob_result);
    return ports;
}
```

---

## Bước 5: Tạo CMakeLists.txt

**File `OsdpCore/CMakeLists.txt`:**
```cmake
cmake_minimum_required(VERSION 3.15)
project(OsdpCore VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_BUILD_TYPE Release)

find_package(PkgConfig REQUIRED)
pkg_check_modules(LIBOSDP REQUIRED libosdp)

add_library(osdpcore STATIC
    OsdpManager.cpp
    SerialChannel_linux.cpp
    FileLogger.cpp
    pch.cpp
)

target_include_directories(osdpcore PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${LIBOSDP_INCLUDE_DIRS}
)

target_link_libraries(osdpcore PRIVATE
    ${LIBOSDP_LIBRARIES}
    pthread
)

target_compile_definitions(osdpcore PRIVATE
    OSDP_STATIC_DEFINE
    LINUX=1
)

install(TARGETS osdpcore
    ARCHIVE DESTINATION lib
    LIBRARY DESTINATION lib
)

install(FILES
    DeviceInfo.h
    OsdpManager.h
    SerialChannel_linux.h
    FileLogger.h
    DESTINATION include/osdpcore
)
```

---

## Bước 6: Build OsdpCore

```bash
cd ~/OsdpCore
mkdir build && cd build
cmake ..
make -j4
sudo make install
sudo ldconfig
```

**Verify:**
```bash
ls -l /usr/local/lib/libosdpcore.*
ls -l /usr/local/include/osdpcore/
```

---

## Bước 7: Test cơ bản

**File `test_osdp.cpp`:**
```cpp
#include <OsdpManager.h>
#include <iostream>

int main() {
    OsdpManager mgr;
    std::cout << "OSDP Manager Test\n";

    auto ports = mgr.ListPorts();
    std::cout << "Available ports:\n";
    for (auto& p : ports) std::cout << "  - " << p << "\n";

    return 0;
}
```

```bash
g++ -std=c++17 -I/usr/local/include/osdpcore test_osdp.cpp -L/usr/local/lib -losdpcore -o test_osdp
./test_osdp
```

---

## Bước 8: Chọn UI & chạy

**Web UI (Python Flask):**
```bash
cd ~ && mkdir osdp-web && cd osdp-web
python3 -m venv venv
source venv/bin/activate
pip install flask flask-cors
# Tạo server.py (xem file riêng)
python3 server.py
# Truy cập: http://<RPi-IP>:5000
```

---

## Bước 9: Thiết lập serial permission

```bash
sudo usermod -a -G dialout $USER
newgrp dialout
```

---

## Tóm tắt nhanh (copy-paste)

```bash
# 1. Tools
sudo apt update && sudo apt install -y build-essential cmake git pkg-config libtool autoconf libudev-dev python3-pip

# 2. libosdp
cd ~ && git clone https://github.com/goToMain/libosdp.git && cd libosdp/build
cmake -DCMAKE_INSTALL_PREFIX=/usr/local -DCMAKE_BUILD_TYPE=Release -DOSDP_PD=ON ..
make -j4 && sudo make install && sudo ldconfig

# 3. OsdpCore (sau khi copy code)
cd ~/OsdpCore/build && cmake .. && make -j4 && sudo make install && sudo ldconfig

# 4. Permission
sudo usermod -a -G dialout $USER

# 5. Test
ls -l /dev/tty*
```
