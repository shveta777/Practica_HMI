// Настраивает последовательный порт и разбирает принятые команды.

#include "uart_handler.h"

#include <cerrno>
#include <cmath>
#include <cstdlib>
#include <fcntl.h>
#include <termios.h>
#include <unistd.h>

int uart_open(const char *device)
{
    const int fd = open(device, O_RDONLY | O_NOCTTY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) {
        return -1;
    }

    termios mode{};
    if (tcgetattr(fd, &mode) == 0) {
        cfmakeraw(&mode);
        mode.c_cflag = (mode.c_cflag | CLOCAL | CREAD) & ~CRTSCTS;
        if (cfsetispeed(&mode, B115200) == 0 &&
            cfsetospeed(&mode, B115200) == 0 &&
            tcsetattr(fd, TCSANOW, &mode) == 0) {
            return fd;
        }
    }

    const int error = errno;
    close(fd);
    errno = error;
    return -1;
}

std::optional<Command> UartParser::feed(char byte)
{
    if (frame_ == Frame::idle) {
        if (byte == 'V' || byte == '{') {
            frame_ = byte == 'V' ? Frame::voltage : Frame::json;
            length_ = 0;
            if (frame_ == Frame::json) {
                line_[length_++] = byte;
            }
        } else if (byte >= '1' && byte <= '5') {
            return Command{static_cast<CommandType>(byte - '0')};
        }
        return std::nullopt;
    }

    if (byte != '\r' && byte != '\n') {
        // До конца пакета цифры остаются данными, даже если буфер заполнен.
        if (length_ < line_.size()) {
            line_[length_++] = byte;
        }
        return std::nullopt;
    }

    const Frame frame = frame_;
    frame_ = Frame::idle;
    if (length_ < 2 || length_ >= line_.size()) {
        return std::nullopt;
    }

    line_[length_] = '\0';
    if (frame == Frame::json) {
        return Command{CommandType::json, 0, {line_.data(), length_}};
    }
    if (line_[0] != '=') {
        return std::nullopt;
    }
    const char *number = line_.data() + 1;
    char *end = nullptr;
    errno = 0;
    const double voltage = std::strtod(number, &end);
    if (errno == 0 && end != number && end == line_.data() + length_ &&
        std::isfinite(voltage) && voltage >= 0) {
        return Command{CommandType::voltage, voltage};
    }

    return std::nullopt;
}
