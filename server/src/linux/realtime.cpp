#include "stylus_cast/realtime.hpp"

#include <pthread.h>
#include <sched.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <time.h>

#include <csignal>

namespace stylus_cast {

namespace {

std::atomic<bool>* g_runningFlag = nullptr;

void onSignal(int /*signal*/) {
    if (g_runningFlag != nullptr) {
        g_runningFlag->store(false, std::memory_order_relaxed);
    }
}

} // namespace

bool platformInit() {
    std::signal(SIGPIPE, SIG_IGN);
    return true;
}

void platformCleanup() {}

void installSignalHandlers(std::atomic<bool>& running) {
    g_runningFlag = &running;
    std::signal(SIGINT, onSignal);
    std::signal(SIGTERM, onSignal);
}

bool makeThreadRealtime() {
    // Wake-ups are otherwise allowed to run up to 50 us late so the kernel can batch them.
    ::prctl(PR_SET_TIMERSLACK, 1UL, 0UL, 0UL, 0UL);

    // SCHED_FIFO needs CAP_SYS_NICE or an rtprio limit (e.g. membership of a realtime/audio group).
    sched_param param{};
    param.sched_priority = sched_get_priority_min(SCHED_FIFO) + 10;
    if (pthread_setschedparam(pthread_self(), SCHED_FIFO, &param) == 0) {
        return true;
    }
    // Next best: a higher nice priority for this thread (may also be refused).
    ::setpriority(PRIO_PROCESS, 0, -10);
    return false;
}

void endThreadRealtime() {}

int64_t monotonicMicros() {
    timespec ts{};
    ::clock_gettime(CLOCK_MONOTONIC, &ts);
    return static_cast<int64_t>(ts.tv_sec) * 1'000'000LL + static_cast<int64_t>(ts.tv_nsec) / 1000;
}

} // namespace stylus_cast
