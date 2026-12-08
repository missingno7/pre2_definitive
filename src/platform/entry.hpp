// Include this in the one file that defines main(): SDL3 needs SDL_main.h there on Android
// (where main becomes SDL_main inside the shared library "main") and on other platforms that
// wrap the entry point. Nothing else in the program includes it.
#pragma once

#include <SDL3/SDL_main.h>
