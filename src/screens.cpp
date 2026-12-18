// Переключает экраны и рисует Workspace со шкалой напряжения.

#include "App.h"

#include <algorithm>
#include <array>
#include <cmath>

void App::button1()
{
    screen_ = Screen::workspace;
    show_workspace();
}

void App::show_workspace()
{
    display_text(&display_);
    stats_sample(&stats_);
    draw_workspace();
}

void App::draw_workspace() const
{
    char cpu[24] = "--", temperature[24] = "--", voltage[32] = "--";
    std::array<char, 49> bar{};
    if (stats_.cpu_percent >= 0) {
        std::snprintf(cpu, sizeof(cpu), "%d%%", stats_.cpu_percent);
    }
    if (std::isfinite(stats_.temperature)) {
        std::snprintf(temperature, sizeof(temperature), "%.1f C", stats_.temperature);
    }
    const auto bar_width = bar.size() - 1;
    int filled = 0;
    std::fill_n(bar.begin(), bar_width, '-');
    if (voltage_) {
        const double ratio = std::min(*voltage_ / voltage_max_, 1.0);
        filled = static_cast<int>(ratio * bar_width);
        std::fill_n(bar.begin(), filled, '#');
        std::snprintf(voltage, sizeof(voltage), "%.2f V", *voltage_);
    }

    dprintf(display_.console,
            "\x1b[H\x1b[1;36mSveta HMI %s\x1b[0m\x1b[K\r\n\r\n"
            "CPU load       %s\x1b[K\r\n"
            "CPU temp       %s\x1b[K\r\n"
            "RAM            %lu / %lu MiB\x1b[K\r\n"
            "Uptime         %lu min\x1b[K\r\n\r\n"
            "%s        %s\x1b[K\r\n"
            "[\x1b[1;35m%.*s\x1b[0;37m%s\x1b[0m] 0 - %.1f V\x1b[K\r\n\r\n"
            "1 Workspace   2 Photo   3 Video   4 JSON   5 Off\x1b[J",
            HMI_VERSION, cpu, temperature, stats_.ram_used / 1024,
            stats_.ram_total / 1024, stats_.uptime / 60,
            demo_ ? "Demo voltage" : "Voltage", voltage, filled, bar.data(), bar.data() + filled, voltage_max_);
}


void App::button2()
{
    stats_ = {};
    voltage_.reset();
    screen_ = Screen::photo;
    show_screen();
}

bool App::show_photo()
{
    if (display_photo(&display_, photo_path_) == 0) {
        return true;
    }

    std::fprintf(stderr, "Cannot display photo: %s\n", photo_path_);
    return false;
}

void App::button3()
{
    player_ = display_video(&display_, video_path_);
    if (player_ <= 0) {
        std::perror("Video");
        show_screen();
    }
}

void App::button4()
{
    json_screen_.select_page("main");
    screen_ = Screen::json;
    show_screen();
}

void App::button5()
{
    stats_ = {};
    voltage_.reset();
    screen_ = Screen::off;
    show_off();
}

void App::show_off()
{
    display_off(&display_);
}
