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
    globfree(&glob_result);

    glob("/dev/ttyACM*", GLOB_NOSORT, NULL, &glob_result);
    for(size_t i = 0; i < glob_result.gl_pathc; i++)
        ports.push_back(glob_result.gl_pathv[i]);
    globfree(&glob_result);

    if (access("/dev/ttyAMA0", F_OK | R_OK | W_OK) == 0) ports.push_back("/dev/ttyAMA0");
    if (access("/dev/ttyS0", F_OK | R_OK | W_OK) == 0) ports.push_back("/dev/ttyS0");

    return ports;
}
