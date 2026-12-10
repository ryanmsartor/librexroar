# LibReXRoar TODO

## Disk control

- [x] Add libretro disk-control interface registration.
- [x] Add M3U/playlist loading and disk-image swap/eject support.
- [x] Add disk writeback patches, write-protection, and format-detection settings.
- [x] Name disk patches from the original filename plus `.lrxpatch`.
- [x] Update disk-control metadata and documentation.
- [x] Add built-core tests for disk callback registration.
- [x] Add disk patch round-trip and repeat-diff tests.
- [x] Verify filename-only patch naming.
- [x] Implement no-content startup with existing Machine/RAM/CPU options.
- [x] Automate save-state determinism and serialize/restore round-trip tests.

## Remaining upstream XRoar exposure gaps

### Cassette
- [x] Expose tape pan, hysteresis, automatic leader padding, and rewrite settings.
- [ ] Expose cassette tape output controls.
  - [ ] Add a save-directory output filename derived from the loaded cassette or content.
  - [ ] Add play/pause, motor, rewind, and stop controls that map to XRoar tape UI tags.
  - [ ] Add tape input/output attachment actions and expose input/output filenames.
  - [ ] Support `-tape-write FILE` and `-tape-ao-rate HZ`.
  - [ ] Flush and close tape output when ejecting, resetting, unloading, or replacing content.
  - [ ] Add disk-control-like UI callbacks for output state and progress, if practical.
  - [ ] Add built-core tests for output opening, state changes, and clean teardown.

### Video
- [ ] Add monochrome and inverted-text settings.
- [ ] Add 60 Hz vertical scaling and frameskip settings.
- [ ] Add composite system, color killer, and sample/subcarrier controls.

### Audio
- [x] Expose audio channel and latency settings.
- [ ] Expose XRoar gain/volume settings.
- [ ] Expose optional audio format and upstream fragment/buffer settings.

### Machine and hardware
- [x] Expose BASIC/Extended BASIC ROM selections.
- [ ] Expose machine cartridge and DOS startup options.
  - [x] Add a DOS Cartridge startup override for BASIC/Auto/named DOS choices.
  - [x] Try named DOS choices against compatible machine candidates before normal Auto fallback.
  - [x] Preserve normal `.rom`/`.ccc` cartridge loading and metadata detection.
  - [ ] Add named cartridge browsing and runtime cartridge swap controls.
  - [ ] Expose Multi-Pak/RACE slot configuration.
  - [ ] Expose Becker host/port and preference controls.
- [ ] Expose RAM organization and initialization settings.
- [ ] Expose VDG type and keyboard-layout settings.

### Input and peripherals
- [ ] Expose custom host keyboard bindings and layouts.
- [ ] Expose printer destination, file, and pipe settings.

### Metadata and compatibility
- [ ] Add memory descriptors if a stable libretro memory interface is implemented.
- [ ] Add native region reporting or preserve PAL/NTSC timing metadata.

### Intentionally desktop-only
- [ ] Keep fullscreen, desktop versusync/UI, GDB, tracing, desktop file requesters,
  OpenGL filtering, and host audio devices unexposed.
