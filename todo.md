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
- [ ] Expose tape pan, hysteresis, automatic leader padding, and rewrite settings.
- [ ] Expose cassette tape output and rewrite controls.

### Video
- [ ] Add monochrome and inverted-text settings.
- [ ] Add 60 Hz vertical scaling and frameskip settings.
- [ ] Add composite system, color killer, and sample/subcarrier controls.

### Audio
- [ ] Expose XRoar gain/volume settings.
- [ ] Expose optional audio format, channel, and buffer settings.

### Machine and hardware
- [ ] Expose BASIC/Extended BASIC ROM selections.
- [ ] Expose RAM organization and initialization settings.
- [ ] Expose VDG type and keyboard-layout settings.
- [ ] Expose machine cartridges, MPI, Becker, and DOS options.

### Input and peripherals
- [ ] Expose custom host keyboard bindings and layouts.
- [ ] Expose printer destination, file, and pipe settings.

### Metadata and compatibility
- [ ] Add memory descriptors if a stable libretro memory interface is implemented.
- [ ] Add native region reporting or preserve PAL/NTSC timing metadata.

### Intentionally desktop-only
- [ ] Keep fullscreen, desktop versusync/UI, GDB, tracing, desktop file requesters,
  OpenGL filtering, and host audio devices unexposed.
