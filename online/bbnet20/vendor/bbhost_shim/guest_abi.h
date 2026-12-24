// SPDX-License-Identifier: GPL-3.0-or-later
// Adapter for the vendored bbhost NpSignaling: the calling convention of the game's imports, as
// PS4_SYSV_ABI.
#pragma once
#if defined(__x86_64__)
#define GUEST_ABI __attribute__((sysv_abi))
#else
#define GUEST_ABI
#endif
