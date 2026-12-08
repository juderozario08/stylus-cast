#include "stylus_cast/tablet_events.hpp"

#include <linux/input-event-codes.h>

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace stylus_cast {

namespace {

// libinput ignores BTN_TOUCH on tablets with a pressure axis and decides tip contact from
// pressure instead: contact starts above 5% of the range and ends below 1%. Contact pressure is
// therefore lifted above that threshold, the way the other backends keep it above zero, so a
// light touch still draws; libinput reports this floor as a pressure of about 0.05.
constexpr int32_t MIN_CONTACT_PRESSURE = (TABLET_MAX_PRESSURE * 6 + 99) / 100;

int32_t scalePressure(double normalized) {
    const double clamped = std::clamp(normalized, 0.0, 1.0);
    const double range   = static_cast<double>(TABLET_MAX_PRESSURE - MIN_CONTACT_PRESSURE);
    return std::clamp<int32_t>(MIN_CONTACT_PRESSURE + static_cast<int32_t>(std::lround(clamped * range)),
                               MIN_CONTACT_PRESSURE, TABLET_MAX_PRESSURE);
}

int32_t scaleTilt(double normalized) {
    // Same convention as the wire format: X positive leaning right, Y positive toward the user.
    return std::clamp<int32_t>(static_cast<int32_t>(std::lround(std::clamp(normalized, -1.0, 1.0) * TABLET_MAX_TILT)),
                               -TABLET_MAX_TILT, TABLET_MAX_TILT);
}

void pushAxes(TabletFrame& frame, TabletPoint at, int32_t pressure, const PenSample& sample) {
    frame.push(EV_ABS, ABS_X, at.x);
    frame.push(EV_ABS, ABS_Y, at.y);
    frame.push(EV_ABS, ABS_PRESSURE, pressure);
    frame.push(EV_ABS, ABS_TILT_X, scaleTilt(sample.tiltX));
    frame.push(EV_ABS, ABS_TILT_Y, scaleTilt(sample.tiltY));
}

} // namespace

void TabletFrame::push(uint16_t type, uint16_t code, int32_t value) {
    if (count_ < items_.size()) {
        items_[count_++] = TabletInput{type, code, value};
    }
}

size_t TabletFrame::size() const {
    return count_;
}

const TabletInput& TabletFrame::operator[](size_t index) const {
    return items_[index];
}

const TabletInput* TabletFrame::begin() const {
    return items_.data();
}

const TabletInput* TabletFrame::end() const {
    return items_.data() + count_;
}

TabletPoint mapToScreen(const PenSample& sample, const ScreenRect& rect) {
    const int32_t maxX = std::max<int32_t>(0, rect.width - 1);
    const int32_t maxY = std::max<int32_t>(0, rect.height - 1);
    const double  nx   = std::clamp(sample.x, 0.0, 1.0);
    const double  ny   = std::clamp(sample.y, 0.0, 1.0);
    return TabletPoint{
        rect.x + static_cast<int32_t>(std::lround(nx * static_cast<double>(maxX))),
        rect.y + static_cast<int32_t>(std::lround(ny * static_cast<double>(maxY))),
    };
}

TabletFrame buildTabletFrame(const PenStep& step, const PenSample& sample, TabletPoint at) {
    TabletFrame  frame;
    const auto   tool  = static_cast<uint16_t>(step.eraser ? BTN_TOOL_RUBBER : BTN_TOOL_PEN);
    const bool   right = step.button == PenButton::Right;

    switch (step.action) {
        case PenAction::ProximityEnter:
            // Its own frame with zero pressure, so libinput does not mistake the first contact
            // pressure for a worn-pen pressure offset.
            frame.push(EV_KEY, tool, 1);
            pushAxes(frame, at, 0, sample);
            break;

        case PenAction::ProximityLeave:
            frame.push(EV_ABS, ABS_PRESSURE, 0);
            frame.push(EV_KEY, BTN_TOUCH, 0);
            frame.push(EV_KEY, BTN_STYLUS, 0);
            frame.push(EV_KEY, tool, 0);
            break;

        case PenAction::Hover:
            pushAxes(frame, at, 0, sample);
            break;

        case PenAction::Press:
            if (right) {
                // A barrel-button stroke: the button without tip contact, which desktops turn into
                // a right-click / right-drag, like the macOS and Windows backends.
                pushAxes(frame, at, 0, sample);
                frame.push(EV_KEY, BTN_STYLUS, 1);
            } else {
                pushAxes(frame, at, scalePressure(sample.pressure), sample);
                frame.push(EV_KEY, BTN_TOUCH, 1);
            }
            break;

        case PenAction::Drag:
            pushAxes(frame, at, right ? 0 : scalePressure(sample.pressure), sample);
            break;

        case PenAction::Release:
            pushAxes(frame, at, 0, sample);
            frame.push(EV_KEY, right ? BTN_STYLUS : BTN_TOUCH, 0);
            break;
    }

    frame.push(EV_SYN, SYN_REPORT, 0);
    return frame;
}

} // namespace stylus_cast
