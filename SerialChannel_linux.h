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
