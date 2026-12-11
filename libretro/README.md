# XRoar libretro adapter

`libretro.c` provides the basic libretro lifecycle and loads a content file
through XRoar's existing command line parser. It follows XRoar's detected
50/60 Hz video standard, outputs each video viewport at its native width with
doubled scanlines (up to 736×552 XRGB8888), and streams mixed stereo audio at
44.1 kHz. The frontend is notified when the video geometry or timing changes.
The Machine core option
defaults to Auto, which uses XRoar's ROM metadata to select the required machine
for recognized ROM cartridges. Unrecognized images fall back to XRoar's first
working profile based on available system ROMs. Select a specific machine to
override automatic selection; changing the option takes effect when content is
next loaded. **Auto machine selection pop-ups** defaults to **Only on failure**,
which reports when the machine cannot be determined and names the fallback.
Choose **Off** to suppress these notices or **Always** to also report successful
automatic selections. The notification setting takes effect when content is
next loaded.

In the **Controls** category, **Suppress BREAK on Escape** defaults to **On**,
so Escape is ignored instead of sending BREAK to the emulated computer. Set it
to **Off** to restore Escape-as-BREAK behavior.

The **TV & Picture** core-option category controls XRoar's video signal and
rendering. TV Input defaults to Auto, preserving the selected machine's signal;
RGB is supported only by the CoCo 3. Composite Renderer selects the composite
decoder. Composite System, Sample Frequency, and Subcarrier Frequency configure the simulated renderer, and Colour Killer disables colour decoding when the signal lacks a colourburst. Picture Area selects the visible crop, and Brightness, Contrast,
Saturation, and Hue adjust the rendered image. Numeric controls use 5-point
steps and can be changed while running. Frontends without categorized core
options show these settings in the regular core-options list.
Frontends that support dynamic option visibility show composite system and
frequency controls when the Simulated renderer is selected, paddle speed when
paddle controls are enabled, and tape rewrite timing when rewrite is enabled.
Hidden settings retain their values.
Save states are supported through
XRoar's native snapshot format in a fixed-size libretro state buffer. Mounted
disk images are referenced by filename, so they must remain available at the
same paths when restoring a state.

The **Media** category exposes cassette pan, read hysteresis, automatic
leader padding, tape rewrite mode, rewrite gap, and rewrite leader. Pan and
hysteresis are startup/load settings; leader padding and rewrite mode are
also applied while running.

**Tape Output** defaults to Off. With CAS content, the core appends recordings
to a temporary copy and stores differences as `<content filename>.lrxpatch` in
the frontend save directory, preserving the original. Reload the original CAS
to reapply the patch. For other content, output goes to a separate
`<content filename>.save.cas`, or `no-content.save.cas` without content; open
that output file as content to load it. The output is closed on reset or
unload and reattached after reset; an on-screen message reports the path or an
error. If saving a patch fails, the temporary tape is retained for recovery.

Starting the core without content boots XRoar into BASIC. The existing Machine,
RAM Size, and CPU Type options apply; Auto uses XRoar's first working profile
and searches firmware in the frontend system directory’s `xroar` subdirectory first, then the system directory. No default cartridge
is attached during no-game startup.

No-game startup can also use the BASIC ROM, Extended BASIC ROM, and 64K BASIC
ROM aliases exposed in Core Options. These options select XRoar ROM-list
entries such as `bas10`, `bas13`, `extbas11`, `d64_1`, `d64_2`, `coco3`,
`coco3p`, and `mc10`. Unsupported aliases are ignored with a log warning.

The **DOS Cartridge** option controls startup cartridge selection. **BASIC**
disables DOS, **Auto** preserves XRoar's normal disk/tape cartridge logic,
and named choices attach DragonDOS, RS-DOS, DeltaDOS, or Becker RS-DOS. Normal
`.rom` and `.ccc` cartridge content continues to use XRoar's cartridge
metadata and type detection.
With **Auto Machine** selected, named DOS choices first try Dragon or CoCo
machine profiles matching that DOS family. If none starts successfully, the
core falls back to normal Auto machine selection and Auto DOS behavior.

Disk images can be loaded directly or swapped through the libretro disk-control
interface. M3U/M3U8 playlists are also supported. **Disk Write Back** saves
only the differences between the in-memory disk image and the original content
as a `.lrxpatch` file in the frontend save directory. The original content
file is never modified. The patch is reapplied on load and regenerated as a
full diff against the original each time disk saves occur. Patch names contain
the original disk filename plus `.lrxpatch` (for example,
`game.ccc.lrxpatch`). The OS-9 and
single-density detection options control XRoar's disk geometry handling.
**Audio Channel** defaults to Stereo and can downmix to Mono. **Audio
Latency** defaults to Normal; Low and High select 4096- and 32768-frame
libretro queues, respectively. The 44.1 kHz signed-16-bit format remains fixed.
**Disk Write Protect** prevents the emulated controller from modifying mounted
disk images.

The adapter is split by responsibility: `libretro.c` owns the libretro
lifecycle and content loading; `options.c`, `input.c`, `video.c`, `audio.c`,
and `state.c` own core options, input, video, audio, and save states
respectively.

Build from the repository root with CMake:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_C_FLAGS_RELEASE="-O3 -DNDEBUG -flto"
cmake --build build --target xroar_libretro
```

The generated core is `build/librexroar_libretro.so` on Linux. CMake stages
XRoar into the build tree, applies the local patches in `patches/xroar/`, runs
XRoar's Autotools configuration, enables Dragon, CoCo 3, and MC-10, and disables
desktop UI and host audio backends. It needs Git, Autoconf/Automake, and a C
compiler. The official libretro API header is vendored at
[`libretro.h`](libretro.h); set `LIBRETRO_INCLUDE_DIR` at configure time to
use a different copy.

To compare builds with and without the XRoar performance patches, use separate
build directories and identical compiler settings. Integration patches remain
enabled in both builds:

```sh
cmake -S . -B build/benchmark-patched -DCMAKE_BUILD_TYPE=Release -DLIBREXROAR_PERFORMANCE_PATCHES=ON
cmake -S . -B build/benchmark-unpatched -DCMAKE_BUILD_TYPE=Release -DLIBREXROAR_PERFORMANCE_PATCHES=OFF
cmake --build build/benchmark-patched --target xroar_libretro --parallel
cmake --build build/benchmark-unpatched --target xroar_libretro --parallel
```

The resulting cores are `build/benchmark-patched/librexroar_libretro.so` and
`build/benchmark-unpatched/librexroar_libretro.so`. Performance patches are enabled by
default. This option affects XRoar patches; optimizations in the libretro
adapter and compiler settings remain active in both builds. The nested XRoar
build uses up to two compiler jobs.

## Profiling and regression tests

Before repeating a previously tested optimization, consult the
[performance experiment log](../PERFORMANCE_EXPERIMENTS.md).

For an unthrottled fixed-frame run without a frontend, compile the headless
benchmark runner on Linux and supply the core, content, and firmware directory:

```sh
cc -O2 -I libretro tools/benchmark-libretro.c -o build/benchmark-libretro -ldl
build/benchmark-libretro build/benchmark-patched/librexroar_libretro.so /path/to/game.rom /path/to/system
```

Optional fourth and fifth arguments set warmup and timed frames (150 and 1800 by
default). The result reports process CPU time, elapsed time, and a hash of the
centre pixel of each rendered frame. The hash is a lightweight diagnostic; it
does not verify the entire image. The runner supplies no player input.

On Linux, profile a repeatable frontend session with `perf stat`:

```sh
tools/profile-libretro.sh -- retroarch \
  -L build/librexroar_libretro.so /path/to/content.rom
```

For call stacks, record a session and inspect it with `perf report`:

```sh
tools/profile-libretro.sh --record /tmp/librexroar-perf.data -- retroarch \
  -L build/librexroar_libretro.so /path/to/content.rom
perf report -i /tmp/librexroar-perf.data
```

Exit the frontend to finish profiling. Compare runs using the same content,
frontend settings, and duration. `perf` permissions and availability depend on
the target system. If `perf` is unavailable, `--time` reports elapsed and CPU
time for the command:

```sh
tools/profile-libretro.sh --time -- retroarch \
  -L build/librexroar_libretro.so /path/to/content.rom
```

Run the video scanline-copy regression test with:

```sh
tests/run-video-copy-test.sh
```

Build the core and run the built-core libretro lifecycle smoke test with:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel --target xroar_libretro libretro_core_smoke_test
ctest --test-dir build --output-on-failure --tests-regex '^core_smoke_test$'
```

The core smoke test covers no-game startup, libretro disk callbacks, save-state
repeat serialization, serialize/restore/serialize behavior, and corrupted-state
rejection.
