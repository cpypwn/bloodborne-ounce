// SPDX-License-Identifier: GPL-3.0-or-later
// Adapter for the vendored bbhost NpSignaling: a call into the game's callback with integer-sized
// arguments (pointers and integers), as BbThd::CallGuest does.
#pragma once
#include "bbport_guest_call.h"

template <typename R, typename... A> R hle_call_guest(void* fn, A... args) {
    return fn ? BbGuest::Call<R>(fn, args...) : R{};
}
