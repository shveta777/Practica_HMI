// Хранит состояние HMI и направляет команды к нужному экрану.

#ifndef SVETA_HMI_APP_H
#define SVETA_HMI_APP_H

#include "display.h"
#include "json_screen.h"
#include "system_stats.h"
#include "uart_handler.h"

#include <cerrno>
#include <cstdio>
#include <optional>
#include <signal.h>
#include <sys/wait.h>
#include <time.h>

enum class Screen { workspace, photo, off, json };

class App {
public:
    App(const char *photo, const char *video, double voltage_max)
        : photo_path_(photo), video_path_(video), voltage_max_(voltage_max)
    {
    }

    ~App()
    {
        if (display_.framebuffer >= 0) {
            stop_video();
            display_text(&display_);
            display_close(&display_);
        }
    }

    int run(int input_fd, bool demo);

private:
    bool on_workspace() const
    {
        return screen_ == Screen::workspace && player_ <= 0;
    }

    void button1();
    void button2();
    void button3();
    void button4();
    void button5();

    bool show_photo();
    void show_workspace();
    void show_off();
    void draw_workspace() const;

    void show_screen()
    {
        switch (screen_) {
        case Screen::off:
            show_off();
            return;
        case Screen::photo:
            if (show_photo()) {
                return;
            }
            screen_ = Screen::workspace;
            break;
        case Screen::json:
            if (display_graphics(&display_) == 0) {
                json_screen_.draw(display_);
                return;
            }
            std::perror("JSON display");
            screen_ = Screen::workspace;
            break;
        case Screen::workspace:
            break;
        }

        show_workspace();
    }

    void handle(const Command &command)
    {
        if (command.type == CommandType::json) {
            if (json_screen_.update(command.payload) && screen_ == Screen::json && player_ <= 0) {
                json_screen_.draw(display_);
            }
            return;
        }

        if (command.type == CommandType::voltage) {
            if (screen_ == Screen::workspace) {
                voltage_ = command.voltage;
                if (on_workspace()) {
                    draw_workspace();
                }
            }
            return;
        }

        stop_video();
        switch (command.type) {
        case CommandType::photo:
            button2();
            break;
        case CommandType::workspace:
            button1();
            break;
        case CommandType::off:
            button5();
            break;
        case CommandType::video:
            button3();
            break;
        case CommandType::json_screen:
            button4();
            break;
        case CommandType::voltage:
        case CommandType::json:
            return;
        }
    }

    void stop_video()
    {
        if (player_ <= 0) {
            return;
        }

        // Дать FFmpeg время освободить framebuffer перед принудительным завершением.
        kill(player_, SIGTERM);
        const timespec pause{0, 50000000};
        for (int attempt = 0; attempt < 8; ++attempt) {
            const pid_t result = waitpid(player_, nullptr, WNOHANG);
            if (result > 0 || (result < 0 && errno == ECHILD)) {
                player_ = 0;
                return;
            }
            nanosleep(&pause, nullptr);
        }

        kill(player_, SIGKILL);
        while (waitpid(player_, nullptr, 0) < 0 && errno == EINTR) {
        }
        player_ = 0;
    }

    void finish_video()
    {
        int status = 0;
        if (player_ > 0 && waitpid(player_, &status, WNOHANG) == player_) {
            player_ = 0;
            if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
                std::fputs("Video playback failed\n", stderr);
            }
            show_screen();
        }
    }

    Display display_{};
    SystemStats stats_{};
    UartParser parser_;
    JsonScreen json_screen_;
    Screen screen_ = Screen::workspace;
    std::optional<double> voltage_;
    const char *photo_path_;
    const char *video_path_;
    double voltage_max_;
    pid_t player_ = 0;
    bool demo_ = false;
};


#endif
