#include "stylus_cast/injector.hpp"

#include "stylus_cast/tablet_events.hpp"

#include <fcntl.h>
#include <linux/input.h>
#include <linux/uinput.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <iostream>
#include <vector>

namespace stylus_cast {

namespace {

constexpr const char* UINPUT_PATH  = "/dev/uinput";
constexpr const char* DEVICE_NAME  = "Stylus-Cast Pen";
constexpr uint16_t    VENDOR_ID    = 0x5343; // "SC"
constexpr uint16_t    PRODUCT_ID   = 0x0001;
// Units per millimetre for ABS_X/Y; libinput needs a resolution to treat the device as a tablet.
constexpr int32_t     XY_RESOLUTION   = TABLET_UNITS_PER_PIXEL * 4;
constexpr int32_t     TILT_RESOLUTION = 57; // units per radian, as the axis is in degrees

void printUinputWarning(int error) {
    std::cerr << "\n========================================================================\n"
                 " [!] WARNING: Cannot open /dev/uinput (" << std::strerror(error) << ")\n"
                 "========================================================================\n"
                 " The pen cannot move the cursor until this user may create input devices:\n";
    if (error == ENOENT || error == ENODEV) {
        std::cerr << "   1. Load the uinput module:  sudo modprobe uinput\n"
                     "      (and to load it at boot: echo uinput | sudo tee /etc/modules-load.d/uinput.conf)\n"
                     "   2. Then follow the permission steps below if it still fails.\n";
    }
    std::cerr << "   Install the udev rule shipped with the server (from the repository root):\n"
                 "     sudo make -C server install-udev\n"
                 "   It gives the logged-in desktop user access to /dev/uinput. Then restart\n"
                 "   stylus-cast-server (log out and back in if it still fails).\n"
                 "========================================================================\n\n";
}

bool setBit(int fd, unsigned long request, int bit) {
    return ::ioctl(fd, request, bit) == 0;
}

bool setupAxis(int fd, uint16_t code, int32_t minimum, int32_t maximum, int32_t resolution) {
    uinput_abs_setup abs{};
    abs.code               = code;
    abs.absinfo.minimum    = minimum;
    abs.absinfo.maximum    = maximum;
    abs.absinfo.resolution = resolution;
    return setBit(fd, UI_SET_ABSBIT, code) && ::ioctl(fd, UI_ABS_SETUP, &abs) == 0;
}

// Union of every display, which is the area compositors and X map an absolute tablet onto.
ScreenRect desktopBounds(ScreenRect fallback) {
    const auto displays = enumerateDisplays();
    if (displays.empty()) {
        return fallback;
    }
    int32_t left = displays.front().bounds.x;
    int32_t top  = displays.front().bounds.y;
    int32_t right  = left + displays.front().bounds.width;
    int32_t bottom = top + displays.front().bounds.height;
    for (const DisplayInfo& d : displays) {
        left   = std::min(left, d.bounds.x);
        top    = std::min(top, d.bounds.y);
        right  = std::max(right, d.bounds.x + d.bounds.width);
        bottom = std::max(bottom, d.bounds.y + d.bounds.height);
    }
    return {left, top, right - left, bottom - top};
}

int createTablet(const ScreenRect& desktop) {
    const int fd = ::open(UINPUT_PATH, O_WRONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) {
        return -1;
    }

    const int32_t maxX = std::max(1, desktop.width) * TABLET_UNITS_PER_PIXEL - 1;
    const int32_t maxY = std::max(1, desktop.height) * TABLET_UNITS_PER_PIXEL - 1;

    bool ok = setBit(fd, UI_SET_EVBIT, EV_SYN) && setBit(fd, UI_SET_EVBIT, EV_KEY) &&
              setBit(fd, UI_SET_EVBIT, EV_ABS) && setBit(fd, UI_SET_KEYBIT, BTN_TOOL_PEN) &&
              setBit(fd, UI_SET_KEYBIT, BTN_TOOL_RUBBER) && setBit(fd, UI_SET_KEYBIT, BTN_TOUCH) &&
              setBit(fd, UI_SET_KEYBIT, BTN_STYLUS) && setBit(fd, UI_SET_PROPBIT, INPUT_PROP_POINTER) &&
              setupAxis(fd, ABS_X, 0, maxX, XY_RESOLUTION) && setupAxis(fd, ABS_Y, 0, maxY, XY_RESOLUTION) &&
              setupAxis(fd, ABS_PRESSURE, 0, TABLET_MAX_PRESSURE, 0) &&
              setupAxis(fd, ABS_TILT_X, -TABLET_MAX_TILT, TABLET_MAX_TILT, TILT_RESOLUTION) &&
              setupAxis(fd, ABS_TILT_Y, -TABLET_MAX_TILT, TABLET_MAX_TILT, TILT_RESOLUTION);

    uinput_setup setup{};
    setup.id.bustype = BUS_VIRTUAL;
    setup.id.vendor  = VENDOR_ID;
    setup.id.product = PRODUCT_ID;
    setup.id.version = 1;
    std::strncpy(setup.name, DEVICE_NAME, UINPUT_MAX_NAME_SIZE - 1);

    ok = ok && ::ioctl(fd, UI_DEV_SETUP, &setup) == 0 && ::ioctl(fd, UI_DEV_CREATE) == 0;
    if (!ok) {
        const int error = errno;
        ::close(fd);
        errno = error;
        return -1;
    }
    return fd;
}

} // namespace

void checkPlatformPermissions(const ServerConfig& config) {
    if (!config.dryRun && ::access(UINPUT_PATH, W_OK) != 0) {
        printUinputWarning(errno);
    }
}

Injector::Injector(ScreenRect activeRect, ScreenRect monitorBounds, uintptr_t /*targetMonitor*/, bool dryRun)
    : activeRect_(activeRect), dryRun_(dryRun) {
    // The tablet spans the whole desktop; the active rect is placed inside it in tablet units.
    const ScreenRect desktop = desktopBounds(monitorBounds);
    activeRect_              = {
        (activeRect.x - desktop.x) * TABLET_UNITS_PER_PIXEL,
        (activeRect.y - desktop.y) * TABLET_UNITS_PER_PIXEL,
        (std::max(1, activeRect.width) - 1) * TABLET_UNITS_PER_PIXEL + 1,
        (std::max(1, activeRect.height) - 1) * TABLET_UNITS_PER_PIXEL + 1,
    };
    lastPoint_ = {activeRect_.x, activeRect_.y};

    if (dryRun_) {
        return;
    }
    fd_ = createTablet(desktop);
    if (fd_ < 0) {
        const int error = errno;
        if (error == EACCES || error == EPERM || error == ENOENT || error == ENODEV) {
            // checkPlatformPermissions() already explained how to fix it.
            std::cerr << "[Warning] Could not create the virtual tablet; pen injection disabled.\n";
        } else {
            std::cerr << "[Warning] Could not create the uinput virtual tablet (" << std::strerror(error)
                      << "); pen injection disabled.\n";
        }
    }
}

Injector::~Injector() {
    streamLost();
    if (fd_ >= 0) {
        ::ioctl(fd_, UI_DEV_DESTROY);
        ::close(fd_);
        fd_ = -1;
    }
}

bool Injector::isAvailable() const {
    return dryRun_ || fd_ >= 0;
}

void Injector::inject(const PenSample& sample) {
    post(state_.onSample(sample), sample, true);
    last_ = sample;
}

void Injector::streamLost() {
    post(state_.onStreamLost(), last_, false);
}

bool Injector::isDown() const {
    return state_.isDown();
}

bool Injector::inProximity() const {
    return state_.inProximity();
}

void Injector::write(const TabletFrame& frame) {
    input_event events[16]{};
    size_t      count = 0;
    for (const TabletInput& in : frame) {
        events[count].type  = in.type;
        events[count].code  = in.code;
        events[count].value = in.value;
        ++count;
    }
    const auto    bytes   = static_cast<ssize_t>(count * sizeof(input_event));
    const ssize_t written = ::write(fd_, events, static_cast<size_t>(bytes));
    if (written != bytes && !warnedWrite_) {
        warnedWrite_ = true;
        std::cerr << "[Warning] Writing to the uinput virtual tablet failed ("
                  << (written < 0 ? std::strerror(errno) : "short write") << ").\n";
    }
}

void Injector::post(const PenSteps& steps, const PenSample& sample, bool sampleIsCurrent) {
    const TabletPoint current = sampleIsCurrent ? mapToScreen(sample, activeRect_) : lastPoint_;
    if (!dryRun_ && fd_ >= 0) {
        for (const PenStep& step : steps) {
            // A release not caused by an UP packet must not smear the stroke to a new position.
            const bool implicitRelease = step.action == PenAction::Release && sample.type != PACKET_TYPE_UP;
            write(buildTabletFrame(step, sample, implicitRelease ? lastPoint_ : current));
        }
    }
    lastPoint_ = current;
}

} // namespace stylus_cast
