# XRoar libretro adapter

`libretro.c` provides the basic libretro lifecycle and loads a content file
through XRoar's existing command line parser. It runs XRoar at 50 frames per
second and currently sends a blank 640×480 XRGB8888 frame and silence to the
frontend. Input, rendered video, audio capture, and save states are not wired
up yet.

Build this file together with XRoar's configured core sources and
`portalib/libporta.a`, excluding `src/main_unix.c`. Include the repository root
and XRoar's `src` and `portalib` directories, link with `-lm`, and link the
result as a shared libretro core. XRoar must be configured with the desired
machine architectures before compiling.
