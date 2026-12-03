// Window, input and presentation through SDL2.  Only compiled when SDL2 is available.
#pragma once
#include <memory>

#include "platform.hpp"

namespace hg {

// Returns nullptr when the program was built without SDL2.
std::unique_ptr<Platform> make_sdl_platform();
bool built_with_sdl();

}  // namespace hg
