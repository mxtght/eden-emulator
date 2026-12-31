// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include "cloud_sync/safety_clock.h"

#ifdef __linux__
#include <ctime>
#elif defined(__APPLE__)
#include <mach/mach_time.h>
#endif

namespace CloudSync {

std::chrono::milliseconds SafetyNow() {
#ifdef __linux__
    // The steady clock stops during sleep there.
    timespec time{};
    if (clock_gettime(CLOCK_BOOTTIME, &time) == 0) {
        return std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::seconds{time.tv_sec} + std::chrono::nanoseconds{time.tv_nsec});
    }
#elif defined(__APPLE__)
    // Same reason.
    mach_timebase_info_data_t base{};
    if (mach_timebase_info(&base) == KERN_SUCCESS && base.denom != 0) {
        const auto ticks = static_cast<long double>(mach_continuous_time());
        return std::chrono::milliseconds{
            static_cast<std::chrono::milliseconds::rep>(ticks * base.numer / base.denom / 1e6L)};
    }
#endif
    return std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch());
}

} // namespace CloudSync
