# XRoar libretro adapter

`libretro.c` provides the basic libretro lifecycle and loads a content file
through XRoar's existing command line parser. It runs XRoar at 50 frames per
second, outputs each video viewport at its native width with doubled scanlines
(up to 736×552 XRGB8888), and streams mixed stereo audio at 44.1 kHz. The
frontend is notified when the video geometry changes. Each libretro joypad
controls the matching XRoar joystick port: the D-pad and left analog stick
control direction, and A/B control the two fire buttons. Keyboard events from
the frontend, including its on-screen keyboard, are passed through to XRoar's
emulated keyboard. The Machine core option defaults to Auto, which uses XRoar's
ROM metadata to select the required machine for recognized ROM cartridges.
Unrecognized images fall back to XRoar's first working profile based on
available system ROMs. Select a specific machine to override automatic
selection; changing the option takes effect when content is next loaded. Paddle
Controls switches horizontal joystick input to incremental control: D-pad
Left/Right nudges at the selected speed, while left-stick X applies a speed
proportional to its deflection. The speed choices are Slow (the previous Normal
rate), Normal (the previous Fast rate), and a faster Fast rate. Bind keyboard
keys to Joypad Left/Right in RetroArch's Port 1 Controls to nudge with a
keyboard. Paddle Controls can be toggled while running.

The **TV & Picture** core-option category controls XRoar's video signal and
rendering. TV Input defaults to Auto, preserving the selected machine's signal;
RGB is supported only by the CoCo 3. Composite Renderer selects the composite
decoder, Picture Area selects the visible crop, and Brightness, Contrast,
Saturation, and Hue adjust the rendered image. Numeric controls use 5-point
steps and can be changed while running. Frontends without categorized core
options show these settings in the regular core-options list. Press Select to
open or close the core's on-screen keyboard;
use the D-pad to choose a key, A to type it, and B to close the overlay. With
the overlay closed, X/Y/L/R/Start map to Space/Enter/Backspace/Shift/Break.
Save states are supported through
XRoar's native snapshot format in a fixed-size libretro state buffer. Mounted
disk images are referenced by filename, so they must remain available at the
same paths when restoring a state.

The adapter is split by responsibility: `libretro.c` owns the libretro
lifecycle and content loading; `options.c`, `input.c`, `video.c`, `audio.c`,
and `state.c` own core options, input, video, audio, and save states
respectively.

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
