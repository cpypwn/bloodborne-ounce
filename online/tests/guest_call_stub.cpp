// SPDX-License-Identifier: GPL-3.0-or-later
// The host tests' "guest" callbacks are native functions.
#include <cstdint>
#include <cstdlib>

extern "C" std::uint64_t runtime_guest_call(const void* fn, int count, const std::uint64_t* a) {
    using U = std::uint64_t;
    if (count != 5) std::abort(); // the signaling callback's
    return reinterpret_cast<U (*)(U, U, U, U, U)>(const_cast<void*>(fn))(a[0], a[1], a[2], a[3], a[4]);
}

extern "C" int bb_leave_active(void) { return 0; }
extern "C" void bb_leave_add_waker(void (*)(void)) {}
