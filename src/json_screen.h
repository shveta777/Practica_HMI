// Описывает экран из JSON и данные его виджетов.

#ifndef JSON_SCREEN_H
#define JSON_SCREEN_H

#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

struct Display;

class JsonScreen {
public:
    bool load(const char *path);
    bool update(std::string_view packet);
    void select_page(const char *page) { page_ = page; }
    void draw(const Display &display) const;

private:
    struct Widget {
        std::string type, id, text, color, background;
        double x, y, width, height, font_size, radius;
    };

    struct Page {
        std::string background;
        std::vector<Widget> widgets;
    };

    double width_ = 1024;
    double height_ = 600;
    std::string page_ = "main";
    std::map<std::string, Page> pages_;
    std::map<std::pair<std::string, std::string>, std::string> values_;
    std::map<std::pair<std::string, std::string>, std::string> colors_;
    std::string packet_;
};

#endif
