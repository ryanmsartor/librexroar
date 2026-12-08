# XRoar libretro adapter

`libretro.c` provides the basic libretro lifecycle and loads a content file
through XRoar's existing command line parser. It runs XRoar at 50 frames per
second, outputs each video viewport at its native width with doubled scanlines
(up to 736×552 XRGB8888), and streams mixed stereo audio at 44.1 kHz. The
frontend is notified when the video geometry changes. Each libretro joypad
controls the matching XRoar joystick port: the D-pad and left analog stick
control direction, and A/B control the two fire buttons. Save states are not
wired up yet.

Build from the repository root with CMake:

```sh
cmake -S . -B build
cmake --build build --target xroar_libretro
```

The generated core is `build/xroar_libretro.so` on Linux. CMake runs XRoar's
Autotools configuration in the build tree, enables Dragon, CoCo 3, and MC-10,
and disables desktop UI and host audio backends. It needs Autoconf/Automake and
a C compiler. The official libretro API header is vendored at
[`libretro.h`](libretro.h); set `LIBRETRO_INCLUDE_DIR` at configure time to
use a different copy.
