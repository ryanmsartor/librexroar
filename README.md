# LibReXRoar
A libretro port of the XRoar project.

Place system firmware in the frontend system directory or its `xroar` subdirectory. The core searches `xroar` first, then the system directory.

## Default Controls

| RetroPad control | Default emulated action |
| --- | --- |
| D-pad / left analog stick | Move the emulated joystick |
| A / B | Joystick fire buttons |
| X / Y | Keyboard N / Y |
| Start | Keyboard Enter |
| L1 / L2 | Keyboard 1 / 2 |
| R2 | Hold to fast-forward |
| Select | Open or dismiss the on-screen keyboard; D-pad chooses a key, A types it, and B switches between letters and symbols |
| L3 / R1 / R3 / right analog stick | Unassigned |
| Keyboard | Type directly using the host keyboard |

On the on-screen keyboard, select **CTRL**, **ALT**, or **SHF** to apply that
modifier to the next key; select it again to cancel. Double-tap a modifier to
type a press and release of that modifier by itself. A modifier's tile turns
green while it is armed. Symbols unavailable on the selected machine are
dimmed.

## Core Options

Core options are grouped into broad categories to make navigation easier.
Default selections are shown in bold.

On frontends that support dynamic visibility, paddle speed appears when Paddle
Controls is on, tape rewrite timing appears when Tape Rewrite is on, and the
composite system and frequencies appear when Composite Renderer is Simulated.
Hidden options retain their saved values.

### Controls

| Option | Values | Description |
| --- | --- | --- |
| RetroPad Actions | Any keyboard key or joystick action; defaults shown in [Default Controls](#default-controls) | Map any RetroPad button to an emulated keyboard key, joystick action, fast-forward action, or on-screen keyboard toggle |
| Left Stick | **Joystick 1 (analog)**, Joystick 2 (analog), Keyboard: Arrow Keys, Disabled | Route the left stick to joystick 1, joystick 2, or keyboard arrow keys, or disable it |
| Right Stick | Joystick 1 (analog), Joystick 2 (analog), Keyboard: Arrow Keys, **Disabled** | Route the right stick to joystick 1, joystick 2, or keyboard arrow keys, or disable it |
| On-Screen Keyboard Opacity | 20%, 40%, 60%, 80%, **100%** | Set the opacity of the on-screen keyboard |
| Suppress BREAK on Escape | **On**, Off | Ignore Escape instead of sending BREAK to the emulated computer |
| Paddle Controls | **Off**, On | Enable incremental D-pad and analog-stick paddle controls for both joysticks |
| Paddle Speed | Slow, **Normal**, Fast | Set the paddle nudge speed |

### Machine

| Option | Values | Description |
| --- | --- | --- |
| Machine | **Auto**, Dragon 32, Dragon 64, CoCo (PAL), CoCo (NTSC), CoCo 2B (PAL), CoCo 2B (NTSC), CoCo 3 (NTSC), CoCo 3 (PAL), MC-10 | Detect the machine from recognized ROM metadata; fallback selection uses available firmware. Reload content to apply |
| Auto machine selection pop-ups | **Only on failure**, Off, Always | Notify only on fallback failure, always notify, or disable notifications. Reload content to apply |
| RAM Size | **Auto**, 2 KB (MC-10), 4 KB, 8 KB, 16 KB, 20 KB (MC-10), 32 KB, 64 KB, 128 KB (CoCo 3), 512 KB (CoCo 3) | Use the machine profile default or override with a supported RAM size. Reload content to apply |
| RAM Organization | **Auto**, 4K x 1, 16K x 1, 16K x 4, 32K x 1, 64K x 1, 256K x 1 | Select a RAM chip organization; some choices only affect compatible machine configurations. Reload content to apply |
| RAM Initialization | **Auto**, Pattern, Clear (all bits 0), Set (all bits 1), Random | Select the power-on RAM contents or preserve the machine profile default. Reload content to apply |
| VDG / GIME Type | **Auto**, MC6847 (Dragon / CoCo / MC-10), MC6847T1 (Dragon / CoCo), GIME 1986 (CoCo 3), GIME 1987 (CoCo 3) | Select the video-chip revision. MC-10 always uses MC6847; the GIME choices apply only to CoCo 3. Reload content to apply |
| CPU Type | **Auto**, 6809, 6309 | Use the profile CPU or select 6809/6309; 6309 is unverified and unsupported by MC-10. Reload content to apply |
| DOS Cartridge | **BASIC**, Auto, DragonDOS, RS-DOS, DeltaDOS, Becker RS-DOS | Control DOS cartridge startup; BASIC disables DOS, Auto preserves XRoar disk/tape logic, and named choices try to select a compatible machine first, then fall back to normal Auto selection plus Auto DOS. Reload content to apply |
| BASIC ROM | **Auto**, bas10, bas11, bas12, bas13, mc10 | Select the primary BASIC ROM alias for CoCo or MC-10 profiles. Reload content to apply |
| Extended BASIC ROM | **Auto**, extbas10, extbas11, d32, d64_1, d64_2, coco3, coco3p | Select the Extended BASIC ROM alias for CoCo, Dragon, or CoCo 3 profiles. Reload content to apply |
| 64K BASIC ROM | **Auto**, d64_1, d64_2 | Select the Dragon 64 64K BASIC alias. Reload content to apply |

### Media

| Option | Values | Description |
| --- | --- | --- |
| Fast Tape Loading | **On**, Off | Enable XRoar's fast cassette loader. Reload content to apply |
| Tape Output | **Off**, On | Enable cassette output; save changes as a patch for CAS content or as a separate CAS file otherwise. Reload content to apply |
| Tape Pan | 0%-100% in 5% steps (**50%**) | Balance cassette signal between left and right channels. Reload content to apply |
| Tape Read Hysteresis | 0%-20% in 1% steps (**1%**) | Set cassette read hysteresis. Reload content to apply |
| Automatic Tape Leader Padding | **On**, Off | Work around abbreviated cassette leaders; update applies while running |
| Tape Rewrite | **Off**, On | Enable cassette rewrite mode. Reload content to apply |
| Tape Rewrite Gap | 100 ms, 250 ms, **500 ms**, 750 ms, 1000 ms, 1500 ms, 2000 ms, 3000 ms, 5000 ms | Set rewrite-mode silence gap. Reload content to apply |
| Tape Rewrite Leader | 64 bytes, 128 bytes, **256 bytes**, 512 bytes, 1024 bytes, 2048 bytes | Set rewrite-mode leader length. Reload content to apply |
| Disk Write Back | **On**, Off | Save disk differences to `game-name.ext.lrxpatch` in the frontend save directory |
| Disk Write Protect | **Off**, On | Prevent the emulated disk controller from writing mounted disks |
| Auto-detect OS-9 Disks | **On**, Off | Detect headerless OS-9 JVC disks. Reload content to apply |
| Auto-detect Single-density Disks | **On**, Off | Detect 10-sector-per-track disks. Reload content to apply |
| Audio Channel | **Stereo**, Mono | Stereo preserves left/right output; Mono downmixes to identical left/right callback channels. Reload content to apply |
| Audio Latency | Low, **Normal**, High | Low uses a 4096-frame queue, Normal uses 16384 frames, and High uses 32768 frames. Reload content to apply |

To save to cassette, enable **Tape Output** and reload the content (or restart
without content). Use the emulated computer's normal cassette save command.
For CAS content, recordings are appended to a working copy and saved as
`<content filename>.lrxpatch` in the frontend's save directory; the original
CAS file remains unchanged. Load the original CAS again to reapply the patch,
then use the emulated computer's normal cassette load command. For other content
the output is `<content filename>.save.cas`, or `no-content.save.cas` for a
no-content session; open that CAS file as content to load recordings. A message
shows where changes are saved.
Resetting or unloading the core closes the output tape; a reset reattaches it
for further saves. Keep the patch or output file to retain the recordings.

### TV & Picture

| Option | Values | Description |
| --- | --- | --- |
| TV Input | **Auto**, S-Video / no cross-colour, Composite (blue-red), Composite (red-blue), RGB (CoCo 3 only) | Use the machine default; CoCo 3 can select RGB |
| Composite Renderer | **Default (5-bit)**, None, Simple, Partial NTSC, Simulated | Select composite decoding |
| Composite System | **Auto**, PAL-I, PAL-M, NTSC | Select the colour system for simulated composite video; Auto uses the machine default |
| Composite Sample Frequency | **Auto**, 14.31818 MHz, 14.218 MHz, 14.23753 MHz | Select the sample frequency for simulated composite video |
| Composite Subcarrier Frequency | **Auto**, 4.43361875 MHz, 3.579545 MHz | Select the colour subcarrier frequency for simulated composite video |
| Colour Killer | **Off**, On | Disable colour decoding when the composite signal lacks a colourburst |
| Picture Area | **Auto**, Zoomed (512x384), Title (640x480), Action (720x540), Underscan (736x552) | Select the visible picture crop |
| Brightness | 0-100 in 5-point steps (**50**) | Adjust brightness while running |
| Contrast | 0-100 in 5-point steps (**50**) | Adjust contrast while running |
| Saturation | 0-100 in 5-point steps (**50**) | Adjust colour saturation while running |
| Hue | -175 to 180 in 5-degree steps (**0**) | Adjust composite colour phase while running |

### Performance

| Option | Values | Description |
| --- | --- | --- |
| Frameskip | **0**, 1, 2, 3, 4, 5, Auto | 0 renders every frame; 1-5 skip that many frames between rendered frames. Auto increases frameskip up to 5 when emulation stays near its frame-time limit, then decreases it after sustained headroom. Auto requires frontend performance timing support |

## Sources and licenses

- [XRoar](https://www.6809.org.uk/git/xroar.git) — GPL-3.0-or-later ([license](xroar/COPYING.GPL)); some included components use LGPL-3.0-or-later ([license](xroar/COPYING.LGPL)).
- [Libretro API header](https://github.com/libretro/libretro-common/blob/master/include/libretro.h) — MIT license, included in the [vendored header](libretro/libretro.h).
- This repository's license: [GPL-3.0-or-later](LICENSE).
