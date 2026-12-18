// Запускает HMI и читает команды в основном цикле.

#include "App.h"

#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <poll.h>
#include <signal.h>
#include <unistd.h>

namespace {

using Clock = std::chrono::steady_clock;

volatile sig_atomic_t stopping = 0;

void stop_requested(int)
{
    stopping = 1;
}

} // namespace

int App::run(int inputFd, bool demo)
{
    if (display_open(&display_) < 0) {
        std::perror("HDMI display");
        return EXIT_FAILURE;
    }

    demo_ = demo;
    if (!json_screen_.load("src/ui_config.json")) {
        std::fputs("Cannot load src/ui_config.json\n", stderr);
    }
    json_screen_.select_page("main");
    show_screen();
    const auto started = Clock::now();
    auto last_update = started;
    pollfd input{inputFd, POLLIN, 0};
    char bytes[128];
    while (!stopping) {
        const int ready = poll(&input, 1, 150);
        if (ready < 0) {
            if (errno == EINTR) {
                continue;
            }
            std::perror("poll");
            return EXIT_FAILURE;
        }
        if (input.revents & (POLLERR | POLLNVAL)) {
            std::fputs("UART disconnected\n", stderr);
            return EXIT_FAILURE;
        }
        if (input.revents & (POLLIN | POLLHUP)) {
            const ssize_t count = read(inputFd, bytes, sizeof(bytes));
            if (count == 0) {
                return EXIT_SUCCESS;
            }
            if (count < 0 && errno != EAGAIN && errno != EINTR) {
                std::perror("UART read");
                return EXIT_FAILURE;
            }
            for (ssize_t index = 0; index < count; ++index) {
                if (const auto command = parser_.feed(bytes[index])) {
                    handle(*command);
                }
            }
        }

        finish_video();
        const auto now = Clock::now();
        if (on_workspace() && now - last_update >= std::chrono::seconds(1)) {
            if (demo) {
                const auto seconds = std::chrono::duration_cast<std::chrono::seconds>(now - started).count();
                int step = seconds % 16;
                // Демо плавно проходит от 10% до 90% шкалы и обратно.
                if (step > 8) {
                    step = 16 - step;
                }
                voltage_ = voltage_max_ * (step + 1) / 10.0;
            }
            stats_sample(&stats_);
            draw_workspace();
            last_update = now;
        }
    }
    return EXIT_SUCCESS;
}


int main(int argc, char **argv)
{
    if (argc > 4) {
        std::fprintf(stderr, "Usage: %s [uart-device|--stdin|--demo] [photo.jpg] [video.mp4]\n", argv[0]);
        return EXIT_FAILURE;
    }

    double voltage_max = 24.0;
    if (const char *limit = std::getenv("HMI_MAX_VOLTAGE")) {
        char *end = nullptr;
        voltage_max = std::strtod(limit, &end);
        if (end == limit || *end != '\0' || !std::isfinite(voltage_max) || voltage_max <= 0) {
            std::fprintf(stderr, "Invalid HMI_MAX_VOLTAGE: %s\n", limit);
            return EXIT_FAILURE;
        }
    }

    const char *input = argc > 1 ? argv[1] : "/dev/ttyS5";
    const bool demo = std::strcmp(input, "--demo") == 0;
    const bool use_stdin = demo || std::strcmp(input, "--stdin") == 0;
    const int input_fd = use_stdin ? STDIN_FILENO : uart_open(input);
    if (input_fd < 0) {
        std::perror(input);
        return EXIT_FAILURE;
    }

    struct sigaction action{};
    action.sa_handler = stop_requested;
    sigemptyset(&action.sa_mask);
    sigaction(SIGTERM, &action, nullptr);
    sigaction(SIGINT, &action, nullptr);

    App app(argc > 2 ? argv[2] : "media/img/button-1.jpg",
            argc > 3 ? argv[3] : "media/video/demo.mp4", voltage_max);
    const int result = app.run(input_fd, demo);
    if (!use_stdin) {
        close(input_fd);
    }
    return result;
}
