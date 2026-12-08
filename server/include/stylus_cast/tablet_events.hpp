#pragma once

#include "stylus_cast/display.hpp"
#include "stylus_cast/pen_sample.hpp"
#include "stylus_cast/pen_state.hpp"

#ifdef _WIN32
#include <windows.h>
#include <optional>
#elif defined(__APPLE__)
#include <ApplicationServices/ApplicationServices.h>
#elif defined(__linux__)
#include <array>
#include <cstddef>
#include <cstdint>
#endif

namespace stylus_cast {

#ifdef _WIN32

// Maps normalized coordinates into `rect` in virtual screen pixel coordinates.
// The far edge maps to the last pixel inside the display rather than one past it.
POINT mapToScreen(const PenSample& sample, const ScreenRect& rect);

// Builds a Windows Ink synthetic pen input frame; returns nullopt for ProximityEnter,
// which is signaled via `isNew` (POINTER_FLAG_NEW) on the immediately following frame.
std::optional<POINTER_TYPE_INFO> buildPointerInput(const PenStep&   step,
                                                   const PenSample& sample,
                                                   POINT            at,
                                                   bool             isNew);

#elif defined(__APPLE__)

// Maps normalized coordinates into `rect` in macOS global logical coordinates.
// The far edge maps to the last point inside the display rather than one past it.
CGPoint mapToScreen(const PenSample& sample, const ScreenRect& rect);

// The caller owns the returned event; may be null.
CGEventRef createEvent(CGEventSourceRef source, const PenStep& step, const PenSample& sample, CGPoint at);

#elif defined(__linux__)

// The virtual tablet's axes span the whole desktop at this many units per pixel, so strokes
// keep sub-pixel precision like the macOS backend.
constexpr int32_t TABLET_UNITS_PER_PIXEL = 16;
constexpr int32_t TABLET_MAX_PRESSURE    = 4095;
constexpr int32_t TABLET_MAX_TILT        = 90; // degrees

struct TabletPoint {
    int32_t x = 0;
    int32_t y = 0;
};

// One evdev event (type, code, value), as written to /dev/uinput.
struct TabletInput {
    uint16_t type  = 0;
    uint16_t code  = 0;
    int32_t  value = 0;
};

// Fixed-capacity event list, so the hot path never allocates. Ends with SYN_REPORT.
class TabletFrame {
public:
    void               push(uint16_t type, uint16_t code, int32_t value);
    size_t             size() const;
    const TabletInput& operator[](size_t index) const;
    const TabletInput* begin() const;
    const TabletInput* end() const;

private:
    std::array<TabletInput, 12> items_{};
    size_t                      count_ = 0;
};

// Maps normalized coordinates into `rect`, which is in tablet units.
// The far edge maps to the last unit inside the display rather than one past it.
TabletPoint mapToScreen(const PenSample& sample, const ScreenRect& rect);

// Builds the evdev events for one pen step on a uinput tablet (BTN_TOOL_PEN / BTN_TOOL_RUBBER,
// BTN_TOUCH, BTN_STYLUS, ABS_X/Y, ABS_PRESSURE, ABS_TILT_X/Y), ending in SYN_REPORT.
TabletFrame buildTabletFrame(const PenStep& step, const PenSample& sample, TabletPoint at);

#endif

} // namespace stylus_cast
