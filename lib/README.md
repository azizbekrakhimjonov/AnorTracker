# lib/

Project-private libraries live here (one directory per library).

All AnorTracker application modules are part of the firmware itself and live
in `include/` (headers) and `src/` (implementations). External dependencies
(TinyGPSPlus) are managed by PlatformIO through `lib_deps` in
`platformio.ini` — do not vendor them here.
