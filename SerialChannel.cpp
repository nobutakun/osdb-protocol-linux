#include "pch.h"
#include "SerialChannel.h"

SerialChannel::SerialChannel()
    : m_handle(INVALID_HANDLE_VALUE), m_baudRate(9600)
{}

SerialChannel::~SerialChannel() { Close(); }

bool SerialChannel::Open(const std::string& portName, int baudRate) {
    Close();
    m_baudRate = baudRate;
    m_portName = portName;

    std::string path = portName;
    if (path.find("\\\\.\\") == std::string::npos)
        path = "\\\\.\\" + portName;

    m_handle = CreateFileA(path.c_str(),
        GENERIC_READ | GENERIC_WRITE, 0, nullptr,
        OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);

    if (m_handle == INVALID_HANDLE_VALUE) return false;

    DCB dcb = {};
    dcb.DCBlength = sizeof(DCB);
    if (!GetCommState(m_handle, &dcb)) { Close(); return false; }

    dcb.BaudRate     = BaudRateConst(baudRate);
    dcb.ByteSize     = 8;
    dcb.Parity       = NOPARITY;
    dcb.StopBits     = ONESTOPBIT;
    dcb.fBinary      = TRUE;
    dcb.fParity      = FALSE;
    dcb.fOutxCtsFlow = FALSE;
    dcb.fOutxDsrFlow = FALSE;
    dcb.fRtsControl  = RTS_CONTROL_ENABLE;
    dcb.fDtrControl  = DTR_CONTROL_ENABLE;
    if (!SetCommState(m_handle, &dcb)) { Close(); return false; }

    COMMTIMEOUTS to = {};
    to.ReadIntervalTimeout         = 10;
    to.ReadTotalTimeoutMultiplier  = 0;
    to.ReadTotalTimeoutConstant    = 100;
    to.WriteTotalTimeoutMultiplier = 0;
    to.WriteTotalTimeoutConstant   = 500;
    SetCommTimeouts(m_handle, &to);

    SetupComm(m_handle, 4096, 4096);
    PurgeComm(m_handle, PURGE_TXCLEAR | PURGE_RXCLEAR);
    return true;
}

void SerialChannel::Close() {
    if (m_handle != INVALID_HANDLE_VALUE) {
        CloseHandle(m_handle);
        m_handle = INVALID_HANDLE_VALUE;
    }
}

int SerialChannel::Send(uint8_t* buf, int len) {
    if (!IsOpen()) return -1;
    DWORD written = 0;
    return WriteFile(m_handle, buf, len, &written, nullptr) ? (int)written : -1;
}

int SerialChannel::Recv(uint8_t* buf, int maxLen) {
    if (!IsOpen()) return -1;
    DWORD read = 0;
    return ReadFile(m_handle, buf, maxLen, &read, nullptr) ? (int)read : -1;
}

void SerialChannel::Flush() {
    if (IsOpen())
        PurgeComm(m_handle, PURGE_TXCLEAR | PURGE_RXCLEAR);
}

DWORD SerialChannel::BaudRateConst(int baud) const {
    switch (baud) {
        case 9600:   return CBR_9600;
        case 19200:  return CBR_19200;
        case 38400:  return CBR_38400;
        case 57600:  return CBR_57600;
        case 115200: return CBR_115200;
        default:     return CBR_9600;
    }
}

std::vector<std::string> SerialChannel::ListPorts() {
    std::vector<std::string> ports;
    for (int i = 1; i <= 256; ++i) {
        std::string name = "COM" + std::to_string(i);
        HANDLE h = CreateFileA(("\\\\.\\" + name).c_str(),
            GENERIC_READ | GENERIC_WRITE, 0, nullptr,
            OPEN_EXISTING, 0, nullptr);
        if (h != INVALID_HANDLE_VALUE) {
            ports.push_back(name);
            CloseHandle(h);
        }
    }
    return ports;
}
