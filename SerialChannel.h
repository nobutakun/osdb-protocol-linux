#pragma once
#include <windows.h>
#include <cstdint>
#include <string>
#include <vector>

class SerialChannel {
public:
    SerialChannel();
    ~SerialChannel();

    bool Open(const std::string& portName, int baudRate);
    void Close();
    bool IsOpen() const { return m_handle != INVALID_HANDLE_VALUE; }
    int  GetBaudRate() const { return m_baudRate; }

    int  Send(uint8_t* buf, int len);
    int  Recv(uint8_t* buf, int maxLen);
    void Flush();

    static std::vector<std::string> ListPorts();

private:
    HANDLE      m_handle;
    int         m_baudRate;
    std::string m_portName;

    DWORD BaudRateConst(int baud) const;
};
