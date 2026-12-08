#include "stylus_cast/display.hpp"

#include <dlfcn.h>

#include <algorithm>
#include <array>
#include <cstdlib>
#include <cstring>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <string>

namespace stylus_cast {

namespace {

// Minimal Xlib / XRandR 1.5 declarations. The libraries are loaded at run time, so the server
// builds without X development headers and still runs where there is no X server or XWayland.
using XDisplay = struct _XDisplay;
using XID      = unsigned long;
using Atom     = unsigned long;
using Window   = XID;
using Bool     = int;

struct XRRMonitorInfo {
    Atom  name;
    Bool  primary;
    Bool  automatic;
    int   noutput;
    int   x;
    int   y;
    int   width;
    int   height;
    int   mwidth;
    int   mheight;
    XID*  outputs;
};

using XOpenDisplayFn       = XDisplay* (*)(const char*);
using XCloseDisplayFn      = int (*)(XDisplay*);
using XDefaultRootWindowFn = Window (*)(XDisplay*);
using XDefaultScreenFn     = int (*)(XDisplay*);
using XDisplayDimFn        = int (*)(XDisplay*, int);
using XGetAtomNameFn       = char* (*)(XDisplay*, Atom);
using XFreeFn              = int (*)(void*);
using XRRGetMonitorsFn     = XRRMonitorInfo* (*)(XDisplay*, Window, Bool, int*);
using XRRFreeMonitorsFn    = void (*)(XRRMonitorInfo*);

template <typename Fn>
Fn symbol(void* library, const char* name) {
    return library == nullptr ? nullptr : reinterpret_cast<Fn>(::dlsym(library, name));
}

void* openLibrary(const char* soname, const char* fallback) {
    void* library = ::dlopen(soname, RTLD_LAZY | RTLD_LOCAL);
    return library != nullptr ? library : ::dlopen(fallback, RTLD_LAZY | RTLD_LOCAL);
}

// ---- Wayland ----------------------------------------------------------------------------------
// The compositor's own layout (xdg-output logical positions), which is what it maps an absolute
// tablet onto. XWayland's RandR view can differ from it, e.g. stacked monitors shown in a row.
// libwayland-client is loaded at run time and the xdg-output protocol is described by hand, so no
// Wayland development packages or generated protocol code are needed.

struct wl_proxy;
struct wl_display;
struct wl_interface;

struct wl_message {
    const char*                name;
    const char*                signature;
    const struct wl_interface** types;
};

struct wl_interface {
    const char*              name;
    int                      version;
    int                      method_count;
    const struct wl_message* methods;
    int                      event_count;
    const struct wl_message* events;
};

using WlDisplayConnectFn    = wl_display* (*)(const char*);
using WlDisplayDisconnectFn = void (*)(wl_display*);
using WlDisplayRoundtripFn  = int (*)(wl_display*);
using WlMarshalCtorFn       = wl_proxy* (*)(wl_proxy*, uint32_t, const wl_interface*, ...);
using WlMarshalCtorVerFn    = wl_proxy* (*)(wl_proxy*, uint32_t, const wl_interface*, uint32_t, ...);
using WlMarshalFn           = void (*)(wl_proxy*, uint32_t, ...);
using WlAddListenerFn       = int (*)(wl_proxy*, void (**)(void), void*);
using WlProxyDestroyFn      = void (*)(wl_proxy*);

const wl_interface* g_nullTypes[2] = {nullptr, nullptr};
const wl_interface* g_getXdgOutputTypes[2] = {nullptr, nullptr}; // filled in at run time

extern const wl_interface g_xdgOutputInterface;

const wl_message g_xdgOutputManagerRequests[] = {
    {"destroy", "", g_nullTypes},
    {"get_xdg_output", "no", g_getXdgOutputTypes},
};
const wl_interface g_xdgOutputManagerInterface = {
    "zxdg_output_manager_v1", 3, 2, g_xdgOutputManagerRequests, 0, nullptr,
};

const wl_message g_xdgOutputRequests[] = {
    {"destroy", "", g_nullTypes},
};
const wl_message g_xdgOutputEvents[] = {
    {"logical_position", "ii", g_nullTypes},
    {"logical_size", "ii", g_nullTypes},
    {"done", "", g_nullTypes},
    {"name", "2s", g_nullTypes},
    {"description", "2s", g_nullTypes},
};
const wl_interface g_xdgOutputInterface = {
    "zxdg_output_v1", 3, 1, g_xdgOutputRequests, 5, g_xdgOutputEvents,
};

constexpr uint32_t WL_OUTPUT_MODE_CURRENT = 0x1;

struct WaylandOutput {
    wl_proxy* output    = nullptr;
    wl_proxy* xdgOutput = nullptr;
    uint32_t  globalName = 0;
    int32_t   transform  = 0;
    int32_t   pixelW     = 0;
    int32_t   pixelH     = 0;
    int32_t   x          = 0;
    int32_t   y          = 0;
    int32_t   w          = 0;
    int32_t   h          = 0;
    bool      hasLogical = false;
    std::string name;
};

struct WaylandState {
    const wl_interface*        outputInterface = nullptr;
    WlMarshalCtorVerFn         bind            = nullptr;
    wl_proxy*                  manager         = nullptr;
    uint32_t                   managerVersion  = 0;
    std::vector<WaylandOutput> outputs;
};

void onGlobal(void* data, wl_proxy* registry, uint32_t name, const char* interface, uint32_t version) {
    auto* state = static_cast<WaylandState*>(data);
    if (std::strcmp(interface, "wl_output") == 0) {
        WaylandOutput out;
        out.globalName = name;
        out.output     = state->bind(registry, 0, state->outputInterface, std::min<uint32_t>(version, 2), name,
                                     state->outputInterface->name, std::min<uint32_t>(version, 2), nullptr);
        if (out.output != nullptr) {
            state->outputs.push_back(std::move(out));
        }
    } else if (std::strcmp(interface, g_xdgOutputManagerInterface.name) == 0 && state->manager == nullptr) {
        state->managerVersion = std::min<uint32_t>(version, 2);
        state->manager = state->bind(registry, 0, &g_xdgOutputManagerInterface, state->managerVersion, name,
                                     g_xdgOutputManagerInterface.name, state->managerVersion, nullptr);
    }
}

void onGlobalRemove(void*, wl_proxy*, uint32_t) {}

WaylandOutput* outputFor(void* data, wl_proxy* proxy) {
    for (WaylandOutput& out : static_cast<WaylandState*>(data)->outputs) {
        if (out.output == proxy || out.xdgOutput == proxy) {
            return &out;
        }
    }
    return nullptr;
}

void onGeometry(void* data, wl_proxy* proxy, int32_t, int32_t, int32_t, int32_t, int32_t, const char*, const char*,
                int32_t transform) {
    if (WaylandOutput* out = outputFor(data, proxy)) {
        out->transform = transform;
    }
}

void onMode(void* data, wl_proxy* proxy, uint32_t flags, int32_t width, int32_t height, int32_t) {
    WaylandOutput* out = outputFor(data, proxy);
    if (out != nullptr && (flags & WL_OUTPUT_MODE_CURRENT) != 0) {
        out->pixelW = width;
        out->pixelH = height;
    }
}

void onOutputDone(void*, wl_proxy*) {}
void onScale(void*, wl_proxy*, int32_t) {}

void onLogicalPosition(void* data, wl_proxy* proxy, int32_t x, int32_t y) {
    if (WaylandOutput* out = outputFor(data, proxy)) {
        out->x = x;
        out->y = y;
    }
}

void onLogicalSize(void* data, wl_proxy* proxy, int32_t width, int32_t height) {
    if (WaylandOutput* out = outputFor(data, proxy)) {
        out->w          = width;
        out->h          = height;
        out->hasLogical = true;
    }
}

void onXdgDone(void*, wl_proxy*) {}

void onXdgName(void* data, wl_proxy* proxy, const char* name) {
    if (WaylandOutput* out = outputFor(data, proxy); out != nullptr && name != nullptr) {
        out->name = name;
    }
}

void onXdgDescription(void*, wl_proxy*, const char*) {}

template <typename... Fns>
std::array<void (*)(void), sizeof...(Fns)> listener(Fns... fns) {
    return {reinterpret_cast<void (*)(void)>(fns)...};
}

std::vector<DisplayInfo> enumerateWayland() {
    std::vector<DisplayInfo> displays;
    if (std::getenv("WAYLAND_DISPLAY") == nullptr) {
        return displays;
    }
    void* lib = openLibrary("libwayland-client.so.0", "libwayland-client.so");
    if (lib == nullptr) {
        return displays;
    }
    const auto connect    = symbol<WlDisplayConnectFn>(lib, "wl_display_connect");
    const auto disconnect = symbol<WlDisplayDisconnectFn>(lib, "wl_display_disconnect");
    const auto roundtrip  = symbol<WlDisplayRoundtripFn>(lib, "wl_display_roundtrip");
    const auto marshalNew = symbol<WlMarshalCtorFn>(lib, "wl_proxy_marshal_constructor");
    const auto marshalVer = symbol<WlMarshalCtorVerFn>(lib, "wl_proxy_marshal_constructor_versioned");
    const auto marshal    = symbol<WlMarshalFn>(lib, "wl_proxy_marshal");
    const auto addLsn     = symbol<WlAddListenerFn>(lib, "wl_proxy_add_listener");
    const auto destroy    = symbol<WlProxyDestroyFn>(lib, "wl_proxy_destroy");
    const auto* registryInterface = static_cast<const wl_interface*>(::dlsym(lib, "wl_registry_interface"));
    const auto* outputInterface   = static_cast<const wl_interface*>(::dlsym(lib, "wl_output_interface"));
    if (connect == nullptr || disconnect == nullptr || roundtrip == nullptr || marshalNew == nullptr ||
        marshalVer == nullptr || marshal == nullptr || addLsn == nullptr || destroy == nullptr ||
        registryInterface == nullptr || outputInterface == nullptr) {
        ::dlclose(lib);
        return displays;
    }
    g_getXdgOutputTypes[0] = &g_xdgOutputInterface;
    g_getXdgOutputTypes[1] = outputInterface;

    wl_display* display = connect(nullptr);
    if (display == nullptr) {
        ::dlclose(lib);
        return displays;
    }

    WaylandState state;
    state.outputInterface = outputInterface;
    state.bind            = marshalVer;
    state.outputs.reserve(16);

    static auto registryListener = listener(onGlobal, onGlobalRemove);
    static auto outputListener   = listener(onGeometry, onMode, onOutputDone, onScale);
    static auto xdgListener      = listener(onLogicalPosition, onLogicalSize, onXdgDone, onXdgName, onXdgDescription);

    // wl_display.get_registry is request 1 (0 is sync).
    wl_proxy* registry = marshalNew(reinterpret_cast<wl_proxy*>(display), 1, registryInterface, nullptr);
    if (registry != nullptr) {
        addLsn(registry, registryListener.data(), &state);
        roundtrip(display); // globals
        for (WaylandOutput& out : state.outputs) {
            addLsn(out.output, outputListener.data(), &state);
            if (state.manager != nullptr) {
                out.xdgOutput = marshalNew(state.manager, 1, &g_xdgOutputInterface, nullptr, out.output);
                if (out.xdgOutput != nullptr) {
                    addLsn(out.xdgOutput, xdgListener.data(), &state);
                }
            }
        }
        roundtrip(display); // output and xdg-output events
        roundtrip(display);
    }

    for (const WaylandOutput& out : state.outputs) {
        if (!out.hasLogical || out.w <= 0 || out.h <= 0) {
            continue;
        }
        const bool  rotated = (out.transform & 1) != 0; // 90 and 270 degree transforms
        DisplayInfo info;
        info.nativeHandle = out.globalName;
        info.deviceName   = out.name;
        info.bounds       = {out.x, out.y, out.w, out.h};
        info.pixelWidth   = static_cast<uint32_t>(std::max(0, rotated ? out.pixelH : out.pixelW));
        info.pixelHeight  = static_cast<uint32_t>(std::max(0, rotated ? out.pixelW : out.pixelH));
        info.isPrimary    = out.x == 0 && out.y == 0;
        displays.push_back(std::move(info));
    }

    for (WaylandOutput& out : state.outputs) {
        if (out.xdgOutput != nullptr) {
            marshal(out.xdgOutput, 0); // destroy
            destroy(out.xdgOutput);
        }
        destroy(out.output);
    }
    if (state.manager != nullptr) {
        marshal(state.manager, 0); // destroy
        destroy(state.manager);
    }
    if (registry != nullptr) {
        destroy(registry);
    }
    disconnect(display);
    ::dlclose(lib);

    if (!displays.empty() && std::none_of(displays.begin(), displays.end(),
                                          [](const DisplayInfo& d) { return d.isPrimary; })) {
        displays.front().isPrimary = true;
    }
    return displays;
}

// ---- X11 --------------------------------------------------------------------------------------
// Monitors as X (or XWayland) lays them out; primary first.
std::vector<DisplayInfo> enumerateX11() {
    std::vector<DisplayInfo> displays;
    void* x11 = openLibrary("libX11.so.6", "libX11.so");
    if (x11 == nullptr) {
        return displays;
    }
    const auto openDisplay  = symbol<XOpenDisplayFn>(x11, "XOpenDisplay");
    const auto closeDisplay = symbol<XCloseDisplayFn>(x11, "XCloseDisplay");
    const auto rootWindow   = symbol<XDefaultRootWindowFn>(x11, "XDefaultRootWindow");
    const auto screenOf     = symbol<XDefaultScreenFn>(x11, "XDefaultScreen");
    const auto widthOf      = symbol<XDisplayDimFn>(x11, "XDisplayWidth");
    const auto heightOf     = symbol<XDisplayDimFn>(x11, "XDisplayHeight");
    const auto atomName     = symbol<XGetAtomNameFn>(x11, "XGetAtomName");
    const auto xFree        = symbol<XFreeFn>(x11, "XFree");
    if (openDisplay == nullptr || closeDisplay == nullptr || rootWindow == nullptr) {
        ::dlclose(x11);
        return displays;
    }

    XDisplay* dpy = openDisplay(nullptr);
    if (dpy == nullptr) {
        ::dlclose(x11);
        return displays;
    }

    void*      xrandr       = openLibrary("libXrandr.so.2", "libXrandr.so");
    const auto getMonitors  = symbol<XRRGetMonitorsFn>(xrandr, "XRRGetMonitors");
    const auto freeMonitors = symbol<XRRFreeMonitorsFn>(xrandr, "XRRFreeMonitors");

    int             count    = 0;
    XRRMonitorInfo* monitors = getMonitors != nullptr ? getMonitors(dpy, rootWindow(dpy), 1, &count) : nullptr;
    for (int i = 0; monitors != nullptr && i < count; ++i) {
        const XRRMonitorInfo& m = monitors[i];
        DisplayInfo           info;
        info.nativeHandle = m.noutput > 0 && m.outputs != nullptr ? static_cast<uintptr_t>(m.outputs[0]) : 0;
        if (atomName != nullptr && m.name != 0) {
            if (char* name = atomName(dpy, m.name)) {
                info.deviceName = name;
                if (xFree != nullptr) {
                    xFree(name);
                }
            }
        }
        info.bounds      = {m.x, m.y, m.width, m.height};
        info.pixelWidth  = static_cast<uint32_t>(std::max(0, m.width));
        info.pixelHeight = static_cast<uint32_t>(std::max(0, m.height));
        info.isPrimary   = m.primary != 0;
        displays.push_back(std::move(info));
    }
    if (monitors != nullptr && freeMonitors != nullptr) {
        freeMonitors(monitors);
    }

    // No RandR 1.5: the whole X screen as one display.
    if (displays.empty() && screenOf != nullptr && widthOf != nullptr && heightOf != nullptr) {
        const int screen = screenOf(dpy);
        DisplayInfo info;
        info.deviceName  = "X Screen " + std::to_string(screen);
        info.bounds      = {0, 0, widthOf(dpy, screen), heightOf(dpy, screen)};
        info.pixelWidth  = static_cast<uint32_t>(std::max(0, info.bounds.width));
        info.pixelHeight = static_cast<uint32_t>(std::max(0, info.bounds.height));
        info.isPrimary   = true;
        if (info.bounds.width > 0 && info.bounds.height > 0) {
            displays.push_back(std::move(info));
        }
    }

    closeDisplay(dpy);
    if (xrandr != nullptr) {
        ::dlclose(xrandr);
    }
    ::dlclose(x11);

    if (!displays.empty() && std::none_of(displays.begin(), displays.end(),
                                          [](const DisplayInfo& d) { return d.isPrimary; })) {
        displays.front().isPrimary = true;
    }
    return displays;
}

// Without X: connected monitors from the kernel, in their current mode. Their arrangement is
// unknown, so they are placed side by side; a single monitor maps exactly.
std::vector<DisplayInfo> enumerateDrm() {
    std::vector<DisplayInfo> displays;
    std::error_code          ec;
    std::vector<std::filesystem::path> connectors;
    for (const auto& entry : std::filesystem::directory_iterator("/sys/class/drm", ec)) {
        const std::string name = entry.path().filename().string();
        if (name.rfind("card", 0) == 0 && name.find('-') != std::string::npos) {
            connectors.push_back(entry.path());
        }
    }
    std::sort(connectors.begin(), connectors.end());

    int32_t nextX = 0;
    for (const auto& path : connectors) {
        std::ifstream statusFile(path / "status");
        std::string   status;
        if (!std::getline(statusFile, status) || status != "connected") {
            continue;
        }
        std::ifstream modesFile(path / "modes");
        std::string   mode;
        unsigned      w = 0;
        unsigned      h = 0;
        if (!std::getline(modesFile, mode) || std::sscanf(mode.c_str(), "%ux%u", &w, &h) != 2 || w == 0 || h == 0) {
            continue;
        }
        const std::string connector = path.filename().string();
        DisplayInfo       info;
        info.deviceName  = connector.substr(connector.find('-') + 1);
        info.bounds      = {nextX, 0, static_cast<int32_t>(w), static_cast<int32_t>(h)};
        info.pixelWidth  = w;
        info.pixelHeight = h;
        info.isPrimary   = displays.empty();
        nextX += static_cast<int32_t>(w);
        displays.push_back(std::move(info));
    }
    return displays;
}

} // namespace

std::vector<DisplayInfo> enumerateDisplays() {
    // On Wayland the compositor's layout is authoritative; XWayland's may be arranged differently.
    std::vector<DisplayInfo> displays = enumerateWayland();
    if (displays.empty()) {
        displays = enumerateX11();
    }
    if (displays.empty()) {
        displays = enumerateDrm();
    }
    std::stable_partition(displays.begin(), displays.end(), [](const DisplayInfo& d) { return d.isPrimary; });
    for (uint32_t i = 0; i < static_cast<uint32_t>(displays.size()); ++i) {
        displays[i].index = i;
    }
    return displays;
}

DisplayInfo defaultFallbackDisplay() {
    DisplayInfo fallback;
    fallback.bounds      = {0, 0, 1920, 1080};
    fallback.pixelWidth  = 1920;
    fallback.pixelHeight = 1080;
    fallback.isPrimary   = true;
    return fallback;
}

void printDisplays(const std::vector<DisplayInfo>& displays) {
    std::cout << "Active Linux Displays (" << displays.size() << "):\n";
    for (const DisplayInfo& d : displays) {
        const double aspect = d.bounds.height > 0 ? static_cast<double>(d.bounds.width) / d.bounds.height : 1.6;
        std::cout << "  [" << d.index << "] " << (d.deviceName.empty() ? "Display" : d.deviceName)
                  << (d.isPrimary ? " (Primary)" : "") << " Bounds=" << d.bounds.width << "x" << d.bounds.height
                  << " Origin=(" << d.bounds.x << "," << d.bounds.y << ") Pixels=" << d.pixelWidth << "x"
                  << d.pixelHeight << " Aspect=" << std::fixed << std::setprecision(3) << aspect << std::defaultfloat
                  << "\n";
    }
}

} // namespace stylus_cast
