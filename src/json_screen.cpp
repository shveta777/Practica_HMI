// Читает макет, обновляет виджеты по UART и рисует экран JSON.

#include "json_screen.h"

#include "display.h"

#include <algorithm>
#include <cairo.h>
#include <nlohmann/json.hpp>
#include <cmath>
#include <cctype>
#include <cstdio>
#include <fstream>
#include <memory>
#include <qrencode.h>

namespace {

using Json = nlohmann::json;

std::string string_member(const Json &object, const char *key, const char *fallback = "")
{
    const auto value = object.find(key);
    if (value != object.end() && value->is_string()) {
        return value->get<std::string>();
    }
    return fallback;
}

double number_member(const Json &object, const char *key, double fallback = 0)
{
    const auto value = object.find(key);
    if (value != object.end() && value->is_number()) {
        return value->get<double>();
    }
    return fallback;
}

void source_color(cairo_t *cr, const std::string &color)
{
    unsigned rgb = 0xffffff;
    if (color.size() == 7 && color.front() == '#') {
        std::sscanf(color.c_str() + 1, "%6x", &rgb);
    }
    cairo_set_source_rgb(cr, ((rgb >> 16) & 255) / 255.0, ((rgb >> 8) & 255) / 255.0,
                         (rgb & 255) / 255.0);
}

void rounded_box(cairo_t *cr, double x, double y, double w, double h, double radius)
{
    const double r = std::clamp(radius, 0.0, std::min(w, h) / 2);
    if (r == 0) {
        cairo_rectangle(cr, x, y, w, h);
        return;
    }
    constexpr double quarter = 1.5707963267948966;
    cairo_new_sub_path(cr);
    cairo_arc(cr, x + w - r, y + r, r, -quarter, 0);
    cairo_arc(cr, x + w - r, y + h - r, r, 0, quarter);
    cairo_arc(cr, x + r, y + h - r, r, quarter, 2 * quarter);
    cairo_arc(cr, x + r, y + r, r, 2 * quarter, 3 * quarter);
    cairo_close_path(cr);
}

void draw_text(cairo_t *cr, const std::string &value, const std::string &color,
               double x, double y, double w, double h, double size, bool center)
{
    if (cairo_status(cr) != CAIRO_STATUS_SUCCESS || value.empty() || w <= 0 || h <= 0) {
        return;
    }

    cairo_save(cr);
    cairo_rectangle(cr, x, y, w, h);
    cairo_clip(cr);
    cairo_set_font_size(cr, std::max(1.0, size));
    cairo_text_extents_t extents{};
    cairo_text_extents(cr, value.c_str(), &extents);
    const double offset = center ? std::max(0.0, (w - extents.width) / 2) : 0;
    source_color(cr, color);
    cairo_move_to(cr, x + offset - extents.x_bearing,
                  y + (h - extents.height) / 2 - extents.y_bearing);
    cairo_show_text(cr, value.c_str());
    cairo_restore(cr);
}

void draw_qr(cairo_t *cr, const std::string &value, double x, double y, double w, double h)
{
    const auto qr = std::unique_ptr<QRcode, decltype(&QRcode_free)>(
        QRcode_encodeString8bit(value.c_str(), 0, QR_ECLEVEL_M), QRcode_free);
    if (!qr) {
        return;
    }

    const double module = std::floor(std::min(w, h) / (qr->width + 8));
    if (module < 1) {
        return;
    }
    const double left = x + (w - qr->width * module) / 2;
    const double top = y + (h - qr->width * module) / 2;
    cairo_save(cr);
    cairo_set_antialias(cr, CAIRO_ANTIALIAS_NONE);
    cairo_set_source_rgb(cr, 0, 0, 0);
    for (int row = 0; row < qr->width; ++row) {
        for (int col = 0; col < qr->width; ++col) {
            if (qr->data[row * qr->width + col] & 1) {
                cairo_rectangle(cr, left + col * module, top + row * module, module, module);
            }
        }
    }
    cairo_fill(cr);
    cairo_restore(cr);
}

} // namespace

bool JsonScreen::load(const char *path)
{
    std::ifstream file(path);
    if (!file) {
        return false;
    }

    const Json layout = Json::parse(file, nullptr, false);
    const auto pages = layout.find("pages");
    if (pages == layout.end() || !pages->is_array()) {
        return false;
    }

    const Json screen = layout.value("screen", Json::object());
    width_ = std::max(1.0, number_member(screen, "w", 1024));
    height_ = std::max(1.0, number_member(screen, "h", 600));

    for (const Json &page : *pages) {
        const auto id = string_member(page, "id");
        if (id.empty()) {
            continue;
        }
        Page config{string_member(page, "bg", "#121212"), {}};
        const auto widgets = page.find("widgets");
        if (widgets == page.end() || !widgets->is_array()) {
            continue;
        }
        for (const Json &widget : *widgets) {
            config.widgets.push_back({
                string_member(widget, "type"), string_member(widget, "id"),
                string_member(widget, "text"), string_member(widget, "color", "#ffffff"),
                string_member(widget, "bg", "transparent"), number_member(widget, "x"),
                number_member(widget, "y"), number_member(widget, "w"),
                number_member(widget, "h"), number_member(widget, "fontSize", 24),
                number_member(widget, "radius")
            });
        }
        pages_.insert_or_assign(id, std::move(config));
    }
    if (!pages_.empty() && pages_.count(page_) == 0) {
        page_ = pages_.begin()->first;
    }
    return !pages_.empty();
}

bool JsonScreen::update(std::string_view packet)
{
    const std::string input(packet);
    const Json json = Json::parse(input, nullptr, false);
    if (!json.is_object()) {
        return false;
    }

    const auto command = string_member(json, "cmd");
    const auto id = string_member(json, "id");
    if (!id.empty() && id.size() <= 64) {
        if (command == "set") {
            auto value = json.find("text");
            if (value == json.end() || !value->is_string()) {
                value = json.find("data");
            }

            auto key = std::make_pair(page_, id);
            // Ограничиваем число сохранённых полей во всех сценах.
            if (value != json.end() && value->is_string() && (values_.size() < 48 || values_.count(key) != 0)) {
                values_.insert_or_assign(key, value->get<std::string>());
            }
            const auto color = string_member(json, "color");
            if (color.size() == 7 && color.front() == '#' &&
                std::all_of(color.begin() + 1, color.end(), [](unsigned char ch) {
                    return std::isxdigit(ch) != 0;
                }) && (colors_.size() < 48 || colors_.count(key) != 0)) {
                colors_.insert_or_assign(std::move(key), color);
            }
        }
    }

    packet_ = input;
    return true;
}

void JsonScreen::draw(const Display &display) const
{
    const auto &mode = display.mode;
    if (mode.red.offset != 16 || mode.green.offset != 8 || mode.blue.offset != 0) {
        return;
    }

    // Cairo пишет в тот же XRGB8888-буфер, который выводится на HDMI.
    auto *pixels = display.pixels + mode.yoffset * display.layout.line_length + mode.xoffset * 4;
    auto *surface = cairo_image_surface_create_for_data(pixels, CAIRO_FORMAT_RGB24, mode.xres,
                                                        mode.yres, display.layout.line_length);
    auto *cr = cairo_create(surface);
    cairo_set_source_rgb(cr, 0, 0, 0);
    cairo_paint(cr);

    const double scale = std::min(mode.xres / width_, mode.yres / height_);
    cairo_translate(cr, (mode.xres - width_ * scale) / 2, (mode.yres - height_ * scale) / 2);
    cairo_scale(cr, scale, scale);
    cairo_rectangle(cr, 0, 0, width_, height_);
    cairo_clip(cr);
    cairo_select_font_face(cr, "DejaVu Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);

    const auto page = pages_.find(page_);
    source_color(cr, page == pages_.end() ? "#121212" : page->second.background);
    cairo_paint(cr);
    if (page != pages_.end()) {
        for (const auto &widget : page->second.widgets) {
            if (widget.width <= 0 || widget.height <= 0) {
                continue;
            }

            // Индикатор и подпись используют цвет одного статуса из JSON.
            const auto color_key = widget.type == "indicator" ? widget.text : widget.id;
            const auto color = colors_.find({page_, color_key});
            if (widget.type == "indicator") {
                source_color(cr, color == colors_.end() ? widget.color : color->second);
                cairo_arc(cr, widget.x + widget.width / 2, widget.y + widget.height / 2,
                          std::min(widget.width, widget.height) / 2, 0, 6.283185307179586);
                cairo_fill(cr);
                continue;
            }

            if (widget.background != "transparent") {
                source_color(cr, widget.background);
                rounded_box(cr, widget.x, widget.y, widget.width, widget.height, widget.radius);
                cairo_fill(cr);
            }

            const auto update = values_.find({page_, widget.id});
            const auto &value = update == values_.end() ? widget.text : update->second;
            if (widget.type == "qr") {
                draw_qr(cr, value, widget.x, widget.y, widget.width, widget.height);
            } else {
                const auto &text = widget.type == "packet" ? packet_ : value;
                draw_text(cr, text, color == colors_.end() ? widget.color : color->second,
                          widget.x + 12, widget.y, widget.width - 24,
                          widget.height, widget.font_size, true);
            }
        }
    } else {
        draw_text(cr, "UART JSON — " + page_, "#ffffff", 32, 24, width_ - 64, 40, 26, false);
        double y = 80;
        for (auto item = values_.lower_bound({page_, {}}); item != values_.end() &&
             item->first.first == page_ && y + 38 < height_; ++item, y += 38) {
            draw_text(cr, item->first.second + ": " + item->second, "#4ec9b0", 32, y,
                      width_ - 64, 36, 22, false);
        }
        draw_text(cr, packet_, "#aaaaaa", 32, height_ - 50, width_ - 64, 36, 16, false);
    }

    cairo_destroy(cr);
    cairo_surface_flush(surface);
    cairo_surface_destroy(surface);
}
