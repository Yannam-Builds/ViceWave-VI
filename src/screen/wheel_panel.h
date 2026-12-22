#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <string>

namespace wheel_panel {

enum class Face { Title, Body, Strong, Small };
enum class Icon {
    None, XboxB, XboxX, XboxY, XboxLT, XboxRT, XboxRS, XboxView,
    PlayStationCircle, PlayStationSquare, PlayStationTriangle, PlayStationL2,
    PlayStationR2, PlayStationR3, PlayStationCreate,
};
constexpr unsigned iconResource = 201;
constexpr size_t iconCount = static_cast<size_t>(Icon::PlayStationCreate);

struct Button {
    const char* name = "";
    Icon icon = Icon::None;

    bool operator==(const Button& other) const { return name == other.name && icon == other.icon; }
};

struct Row {
    const char* label = "";
    const char* keyboard = "";
    Button xbox, playStation;
    bool enabled = true;

    bool operator==(const Row& other) const {
        return label == other.label && keyboard == other.keyboard && xbox == other.xbox &&
            playStation == other.playStation && enabled == other.enabled;
    }
};

struct Panel {
    bool keyboard = true, controller = true;
    float volume = -1.f;
    std::array<Row, 12> rows;
    size_t count = 0;

    bool operator==(const Panel& other) const {
        return keyboard == other.keyboard && controller == other.controller && volume == other.volume && count == other.count && rows == other.rows;
    }
};

constexpr unsigned ink = 0xFFFFFF, dim = 0xD4CEDA, pink = 0xFF84BA;
constexpr float width = 424;

inline float height(const Panel& panel) {
    return 73 + panel.count * 24.f + (panel.volume >= 0 ? 24.f : 8.f);
}

template <class Paint>
void draw(Paint& paint, const Panel& panel) {
    constexpr float inset = 16, right = width - inset, keyboardX = 196, xboxX = 250, psX = 326;
    constexpr float top = 0;
    const float rowsBottom = top + 73 + panel.count * 24.f;
    paint.surface(0, top, width, height(panel) - top, 16);
    paint.text("Radio controls", inset, top + 11, Face::Title, ink, 1.f, 0);
    paint.text("Action", inset, top + 55, Face::Small, dim, .78f, 0);
    if (panel.keyboard) paint.text("Keyboard", keyboardX, top + 55, Face::Small, dim, .82f, 1);
    if (panel.controller) {
        paint.text("Controller", (xboxX + right) * .5f, top + 36, Face::Small, ink, .91f, 1);
        paint.box(xboxX, top + 51, right - xboxX, 1, 0, dim, .17f);
        paint.text("Xbox", xboxX, top + 55, Face::Small, dim, .82f, 0);
        paint.text("PlayStation", psX, top + 55, Face::Small, dim, .82f, 0);
    }
    paint.box(inset, top + 69, width - 2 * inset, 1, 0, dim, .20f);
    for (size_t i = 0; i < panel.count; ++i) {
        const auto& row = panel.rows[i];
        const float y = top + 73 + i * 24.f;
        const float alpha = row.enabled ? 1.f : .42f;
        if (i) paint.box(inset, y - 2, width - 2 * inset, 1, 0, dim, .09f);
        paint.text(row.label, inset, y + 3, Face::Body, ink, alpha, 0);
        if (panel.keyboard && *row.keyboard) {
            const float size = std::max(21.f, 12.f + 5.3f * std::char_traits<char>::length(row.keyboard));
            paint.box(keyboardX - size / 2, y + 1, size, 17, 5, ink, .15f * alpha);
            paint.text(row.keyboard, keyboardX, y + 3.5f, Face::Small, ink, alpha, 1);
        } else if (panel.keyboard) paint.text("-", keyboardX, y + 3.5f, Face::Small, dim, .45f, 1);
        if (panel.controller) {
            const auto button = [&](float x, const Button& prompt) {
                if (prompt.icon != Icon::None) paint.icon(prompt.icon, x, y - 1, 23, alpha);
                paint.text(*prompt.name ? prompt.name : "-", x + 27, y + 3.5f, Face::Small,
                    *prompt.name ? ink : dim, *prompt.name ? alpha : .45f, 0);
            };
            button(xboxX, row.xbox);
            button(psX, row.playStation);
        }
    }
    if (panel.volume >= 0) {
        paint.box(inset, rowsBottom - 2, width - 2 * inset, 1, 0, dim, .16f);
        paint.text("Volume", inset, rowsBottom + 5, Face::Small, dim, .90f, 0);
        paint.box(69, rowsBottom + 12, right - 69, 3, 1.5f, dim, .20f);
        const float filled = (right - 69) * std::clamp(panel.volume, 0.f, 1.f);
        if (filled > 0) paint.box(69, rowsBottom + 12, filled, 3, 1.5f, pink, 1.f);
    }
}

}  // namespace wheel_panel