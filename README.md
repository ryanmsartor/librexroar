# LibReXRoar
A libretro port of the XRoar project

## Default Controls

| RetroPad control | Default emulated action |
| --- | --- |
| D-pad / left analog stick | Move the emulated joystick |
| A / B | Joystick fire buttons |
| X / Y | Keyboard N / Y |
| Start | Keyboard Enter |
| L1 / L2 | Keyboard 1 / 2 |
| R2 | Hold to fast-forward |
| Select | Open or dismiss the on-screen keyboard; D-pad chooses a key and A types it |
| L3 / R1 / R3 / right analog stick | Unassigned |

| Keyboard | Type directly using the host keyboard |

## Core Options

### Controls

Assign RetroPad buttons to emulated keyboard keys or joystick actions. You can
also assign **Toggle on-screen keyboard** to any RetroPad button; Select has
this action by default. The D-pad moves through the on-screen keyboard and A
types the selected key while it is open. The left and right sticks can be
routed to an emulated joystick or disabled. Use RetroArch's input remapping to
bind your physical controls to those targets.
The mappable actions also include **Fast Forward (hold)** and
**Fast Forward (toggle)**.
**Suppress BREAK on Escape** is on by default, so Escape is ignored instead of
sending BREAK to the emulated computer; turn it off to restore Escape-as-BREAK.

For paddle games, turn on **Paddle Controls**. D-pad Left/Right nudge the
paddle at the selected **Paddle Speed**; left-stick horizontal deflection
adjusts the nudge speed. To nudge with keyboard keys, bind them to Joypad
Left/Right in RetroArch's Port 1 Controls.

### Machine

**Auto** selects a machine from recognized ROM metadata and uses that profile's
default RAM and CPU. Set **RAM Size** or **CPU Type** to override those
defaults; hardware changes apply when content is loaded. Unsupported RAM sizes
are ignored with a warning. **Auto machine selection pop-ups** defaults to
**only on failure**, which explains when a machine cannot be determined and
names the fallback; choose **off** to suppress notices or **always** to also
show successful automatic selections.

### Media

**Fast Tape Loading** is enabled by default. Turn it off if cassette software
does not work with fast loading; the change applies the next time content is
loaded.
**Tape Pan** defaults to center balance, **Tape Read Hysteresis** to 1%, and
**Automatic Tape Leader Padding** to On. **Tape Rewrite** is Off by default,
with a 500 ms rewrite gap and 256-byte rewrite leader. These settings apply
when cassette content is loaded; leader padding and rewrite mode also update
while running.
**Disk Write Back** is enabled by default. Disk eject/swap and M3U playlists
are supported by the libretro disk-control interface. **Auto-detect OS-9
Disks** and **Auto-detect Single-density Disks** control XRoar's disk geometry
detection and apply when disk content is loaded. **Disk Write Protect** is
off by default and can prevent disk writes at runtime.
Disk Write Back stores only a patch from the original content in the frontend
save directory; it never writes emulated disk changes back to the ROM/disk
content file. Patch filenames use the original filename plus `.lrxpatch`
(for example, `game.ccc.lrxpatch`). The patch is loaded automatically when the
content is mounted.

Without game content, LibReXRoar starts XRoar's BASIC prompt. The existing
**Machine**, **RAM Size**, and **CPU Type** options select the startup machine
and hardware profile. With **Machine = Auto**, XRoar selects the first machine
for which it can find a working firmware set. Firmware is searched in the
frontend system directory.

### TV & Picture

Adjust the TV input, composite rendering, picture area, brightness, contrast,
saturation, and hue to tune the displayed image.

## Sources and licenses

- [XRoar](https://www.6809.org.uk/git/xroar.git) — GPL-3.0-or-later ([license](xroar/COPYING.GPL)); some included components use LGPL-3.0-or-later ([license](xroar/COPYING.LGPL)).
- [Libretro API header](https://github.com/libretro/libretro-common/blob/master/include/libretro.h) — MIT license, included in the [vendored header](libretro/libretro.h).
- This repository's license: [GPL-3.0-or-later](LICENSE).
