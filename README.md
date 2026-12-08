# librexroar
A libretro port of the xroar project

## Controls

- **D-pad / left analog stick:** Move the emulated joystick.
- **A / B:** Joystick fire buttons.
- **X / Y / L / R / Start:** Emulated Space / Enter / Backspace / Shift / Break.
- **Select:** Open or close the on-screen keyboard. Use the D-pad to choose a
  key, A to type it, and B to close the keyboard.
- **Keyboard:** Type directly using your host keyboard.

For paddle games, turn on **Paddle Controls** in Core Options. D-pad Left/Right
nudge the paddle at the selected **Paddle Speed**; left-stick horizontal
deflection adjusts the nudge speed. To nudge with keyboard keys, bind them to
Joypad Left/Right in RetroArch's Port 1 Controls.

## Sources and licenses

- [XRoar](https://www.6809.org.uk/git/xroar.git) — GPL-3.0-or-later ([license](xroar/COPYING.GPL)); some included components use LGPL-3.0-or-later ([license](xroar/COPYING.LGPL)).
- [Libretro API header](https://github.com/libretro/libretro-common/blob/master/include/libretro.h) — MIT license, included in the [vendored header](libretro/libretro.h).
- This repository's license: [GPL-3.0-or-later](LICENSE).
