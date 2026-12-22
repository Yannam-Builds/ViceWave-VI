#pragma once

#include <algorithm>
#include <cstdio>
#include "wheel_panel.h"

namespace seek_strip {

enum class Prompts { None, Xbox, PlayStation, Both };
constexpr float width = 392, height = 90, timelineY = 44, railY = timelineY + 17.5f;
constexpr float volumeY = 80;   // the receiver volume bar, under the timeline while the volume changes

inline void clockLabel(char (&label)[24], double seconds) {
    const int time = static_cast<int>(std::clamp(seconds, 0., 359999.));
    if (time >= 3600) std::snprintf(label, sizeof label, "%d:%02d:%02d", time / 3600, time / 60 % 60, time % 60);
    else std::snprintf(label, sizeof label, "%d:%02d", time / 60, time % 60);
}

template <class Paint>
void draw(Paint& paint, double position, double duration, Prompts prompts, int direction, unsigned accentRgb = 0xFF84BA) {
    if (!(duration > 0) || !(position >= 0)) return;
    using wheel_panel::Icon;
    const bool xbox = prompts == Prompts::Xbox || prompts == Prompts::Both;
    const bool ps = prompts == Prompts::PlayStation || prompts == Prompts::Both;
    if (xbox) {
        paint.icon(Icon::XboxLT, ps ? 3.f : 26.f, 4, 24, direction < 0 ? 1.f : .83f);
        paint.icon(Icon::XboxRT, ps ? 365.f : 342.f, 4, 24, direction > 0 ? 1.f : .83f);
    }
    if (ps) {
        paint.icon(Icon::PlayStationL2, 26, 4, 24, direction < 0 ? 1.f : .83f);
        paint.icon(Icon::PlayStationR2, 342, 4, 24, direction > 0 ? 1.f : .83f);
    }
    char elapsed[24], total[24];
    clockLabel(elapsed, std::min(position, duration));
    clockLabel(total, duration);
    paint.text(elapsed, 101, 6, 2);
    paint.text(total, 291, 6, 0);

    constexpr float left = 111, right = 281, y = 16;
    const float end = left + (right - left) * static_cast<float>(std::clamp(position / duration, 0., 1.));
    paint.box(left, y, right - left, 3, 1.5f, 0xEEE8F3, .40f);
    if (end > left) paint.box(left, y, end - left, 3, 1.5f, accentRgb, .98f);
    paint.box(end - 2.5f, y - 1, 5, 5, 2.5f, 0xFFF2F8, 1.f);
}

} // namespace seek_strip