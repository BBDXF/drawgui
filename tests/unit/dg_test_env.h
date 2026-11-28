// Portable helpers for the test suite's SDL-adjacent environment setup.
//
// A headless test must not open a real window, and every fixture does that
// the same way: SDL_VIDEODRIVER=dummy. Setting it is spelled differently per
// platform - POSIX has setenv(name, value, overwrite), MSVC has
// _putenv_s(name, value) and no setenv at all. The first MSVC build
// (feat/windows-build) hit setenv missing on Windows, in one test file per
// compile.
//
// A macro keeps every caller spelling identical across platforms.

#pragma once

#include <cstdlib>

#ifdef _WIN32
#  define DG_SET_ENV(name, value) ::_putenv_s((name), (value))
#else
#  define DG_SET_ENV(name, value) ::setenv((name), (value), 1)
#endif

namespace dg {

// Select SDL's dummy video driver so a WindowManager/App fixture never opens
// a real window. Idempotent and safe to call repeatedly.
inline void set_dummy_driver() { DG_SET_ENV("SDL_VIDEODRIVER", "dummy"); }

}  // namespace dg