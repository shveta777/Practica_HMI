// Описывает команды UART и объявляет функции чтения порта.

#ifndef UART_HANDLER_H
#define UART_HANDLER_H

#include <array>
#include <cstddef>
#include <optional>
#include <string_view>

enum class CommandType { workspace = 1, photo, video, json_screen, off, voltage, json };

struct Command {
    CommandType type;
    double voltage = 0;
    std::string_view payload{};
};

class UartParser {
public:
    std::optional<Command> feed(char byte);

private:
    enum class Frame { idle, voltage, json };

    std::array<char, 2048> line_{};
    std::size_t length_ = 0;
    Frame frame_ = Frame::idle;
};

int uart_open(const char *device);

#endif
