// SPDX-License-Identifier: GPL-2.0-or-later
// bbport (Switch): POSIX calls the online module's libraries expect and libnx's C library lacks.
// Included ahead of every online-module source (-include); bb_switch_posix.c has the code.
#pragma once

#include <poll.h>
#include <sys/socket.h>
#include <time.h>

#ifdef __cplusplus
extern "C" {
#endif

// UTC broken-down time to seconds since 1970 (the inverse of gmtime).
time_t timegm(struct tm* tm);
// accept() with SOCK_NONBLOCK applied to the new socket; SOCK_CLOEXEC means nothing here (no exec).
int accept4(int fd, struct sockaddr* addr, socklen_t* len, int flags);
// poll() in short waits: a long one would hold one of the few BSD sessions all along, and
// closing the socket from another thread could go unnoticed until it ends.
int bb_online_poll(struct pollfd* fds, nfds_t count, int timeout);

#ifdef __cplusplus
}
#endif

#ifndef BB_SWITCH_POSIX_IMPL
#define poll(...) bb_online_poll(__VA_ARGS__)
#endif

#ifdef __cplusplus
// devkitA64's std::random_device returns the same sequence on every console and every run.
#include <random>
extern "C" void randomGet(void* buffer, size_t size);
namespace std {
struct bb_random_device {
    using result_type = unsigned int;
    static constexpr result_type min() { return 0; }
    static constexpr result_type max() { return ~0u; }
    result_type operator()() {
        result_type value;
        randomGet(&value, sizeof(value));
        return value;
    }
};
} // namespace std
#define random_device bb_random_device
#endif
