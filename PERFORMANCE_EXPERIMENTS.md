# Performance Experiment Log

Last updated: 2026-12-10

This log records performance experiments that were rejected or did not show a
reliable end-to-end benefit. It is not a list of retained optimizations:
successful changes, including
[`gime-border-fill-batch.patch`](patches/xroar/gime-border-fill-batch.patch),
are intentionally excluded.

Avoid repeating the same implementation on the same baseline and target unless
there is new evidence, a changed workload/toolchain, or a materially different
implementation to test. Small timing differences are not sufficient evidence
by themselves.

## Rejected or inconclusive experiments

| Experiment | Evidence | Outcome |
| --- | --- | --- |
| TCC1014 pixel expansion with `memset` | Real-ROM testing showed no measurable gain. | Discarded; do not substitute bulk writes for scalar expansion without new evidence. |
| Audio queue block-copy optimization | End-to-end real-ROM timing was effectively unchanged. | The implementation remains a local cleanup, but it is not a demonstrated FPS improvement. |
| CoCo 3 cycle-budget branch hint | On 76 ROMs, control used 132.780 CPU seconds and the hinted build 132.648 seconds, about 0.10% faster. | Too small to distinguish from noise; discarded. |
| GIME IRQ/FIRQ unchanged-store skipping | The 76-ROM run was 0.29% slower overall and the median title 0.24% slower. Earlier long pilots also regressed cycles by 0.80% to 2.40%, with about 1.3% more instructions. | Discarded; fewer stores did not offset the extra branch/work. |
| Instruction-breakpoint search rewrite | Five-ROM pilot was 1.63% slower overall. | Discarded. |
| `font_row` once-per-scanline caching | Full suite: cycles +0.045% overall and median title +0.136% slower, despite 0.169% fewer instructions. | Discarded; reduced instruction count did not improve execution time. |
| Precomputed chroma-phase step | Paired 6,000-frame Arkanoid pilots were about 0.65% slower in cycles and 0.68% higher in instructions. | Discarded. |
| Single-slot cartridge ROM read fast path | Full 76-ROM run reduced cycles only 0.1475% and instructions 0.0385%; the candidate was faster on 45/76 titles. | Too small and noisy to keep; discarded. |
| Empty-event-queue fast path | Pilot was about 0.83% slower. | Discarded. Keep event ordering and timing intact. |
| Branchless 5-bit composite black/white checks | Full 76-ROM run: cycles +0.6029% and median title +0.8719% slower, despite 0.2501% fewer instructions; only 30/76 titles were faster. A later Auto pilot also slowed CoCo 3 by about 1.6% in wall time. | Discarded; do not retry the same branchless rewrite without a new workload-specific hypothesis. |
| GIME `cmask` hoisting prototypes | Results varied by version: full-suite cycle deltas of -0.743% and +0.289% were reported. The faster result had only 44/76 titles faster, instructions +0.0167%, and wide per-title variation. | Treat the early prototype results as inconclusive. The later mode-aware render-mode optimization is a separate retained change; benchmark the current version rather than reviving an old prototype. |
| MC6847 scanline local counters | Auto-selected 76-ROM run: throughput +1.84% on CoCo and +4.63% on Dragon 32, but -2.45% on CoCo 3. | Rejected under the no-regression requirement, even though the changed MC6847 path is not used by CoCo 3. |
| 6809 instruction-hook branch hint | Repeated 6,000-frame Auto pilots showed cycle deltas of -0.37% on CoCo, -0.14% on Dragon 32, and +0.71% on CoCo 3; no reliable gain. | Discarded before a full sweep. |
| Event-queue branch hint | Full 76-ROM Auto run: throughput -1.32% on CoCo, +0.15% on CoCo 3, and +4.34% on Dragon 32. | Rejected because it regressed CoCo. |
| GIME scanline mode-field cache | Three 6,000-frame Arkanoid Auto pairs showed +2.43% mean throughput. The full 76-ROM Auto sweep instead measured -0.16% overall: CoCo -0.79%, CoCo 3 -0.32%, Dragon 64 +2.38%; 42/76 titles were faster. | Rejected; the pilot gain did not reproduce across the Auto workload. |
| SAM common low-RAM decode fast path | Full 76-ROM Auto sweep at 3,000 frames/title: -0.05% overall throughput (403.0 vs. 403.2 FPS); CoCo +0.76%, CoCo 3 -0.74%, Dragon 64 -1.72%; 42/76 titles were faster. A branch-hinted variant's three 6,000-frame pilots showed -4.06% CoCo, -0.99% Dragon 64, and -0.55% CoCo 3 mean throughput changes. | Rejected; no overall gain, with measured regressions on CoCo 3 and Dragon 64. The branch-hinted variant also failed to show a pilot gain. |
| NEON scanline doubling | A 640×240 copy microbenchmark improved on ARM64 and ARMhf, with matching pixels. In a pinned ARM64 headless core pilot (1,800 timed frames after 150 warmup frames, three alternating runs per version), mean CPU time rose about 1.2% on Dragon 32 BASIC, 1.7% on CoCo Androne, and 0.9% on CoCo 3 Arkanoid. A separate non-inlined variant still slowed CoCo 3 by about 1.1% in a two-run pilot. Sampled frame hashes matched. | Rejected; isolated copy speed did not translate into faster emulation. The pilot covers only one workload per machine and does not establish performance on ARMhf devices. |
| Composite 5-bit settled black/white fast path | ARM64, LTO, pinned 76-cartridge Auto run (900 timed frames after 150 warmup): aggregate CPU time -0.337%, median title +0.159%, 37/76 faster. CoCo -0.468%, CoCo 3 -0.231%, Dragon 64 -0.057% (only 3/13 Dragon titles faster). Sampled frame hashes and randomized complete scanline comparisons matched. | Rejected; the overall change is too small and inconsistent to establish a speedup. |
| Composite 5-bit uniform 8-pixel fast path | ARM64, non-LTO, same 76-cartridge Auto run: aggregate CPU time +0.239%, median title +0.016%, 37/76 faster. CoCo +0.560%, CoCo 3 -0.122%, Dragon 64 -0.285%. Sampled frame hashes and randomized complete scanline comparisons matched. | Rejected; the mixed-game result did not reproduce the initial pilot gain. |
| Enable LTO by default in Release builds | Two alternating ARM64 headless pilot pairs per machine showed roughly 2.1% less CPU time for Dragon 32 BASIC, 0.5% less for CoCo Androne, and 0.5% more for CoCo 3 Arkanoid; sampled frame hashes matched. LTO also increased build time. | Inconclusive; keep LTO as the documented build option rather than enabling it by default on this evidence. |
| Palette pair lookup reuse | On a pinned ARM64 non-LTO run of 24 Dragon 32 cassette games (900 timed frames after 150 warmup), a shared duplicate-pair fast path increased aggregate CPU time 0.194%, with 13/24 titles faster; randomized complete scanlines and sampled frame hashes matched. A variant checking the two pairs independently slowed three Dragon game pilots by 0.7–2.9% and also slowed CoCo and CoCo 3 pilots. | Rejected; the initial small pilot benefit did not reproduce across the Dragon games. |
| Specialize SAM B3–B0 counter fan-out | A non-LTO ARM64 run of 24 Dragon 32 cassette games reduced aggregate CPU time 0.998%, with 16/24 faster. In a 76-cartridge Auto run, CoCo improved 0.742% and Dragon 64 improved 0.819%, but CoCo 3 slowed 1.202%. Sampled frame hashes matched, as did repeated saved-state hashes for three Dragon games. | Rejected because the CoCo 3 group regressed despite not using the modified SAM path. |
| Inline instruction-breakpoint search | Three alternating baseline/candidate runs for eight Dragon 32 cassette games showed candidate CPU time 0.74% slower overall, with 4/8 faster. CoCo and CoCo 3 pilots were mixed; all sampled frame hashes matched. | Rejected; the small timing differences were inconsistent and did not establish a speedup. |
| SAM lower-32-KiB fast path | Three paired runs on three Dragon 32 cassette games reduced host instruction counts 2.69%, but increased measured CPU time 5.70%; two Auto-selected CoCo cartridges reduced instructions 0.38% but increased CPU time 1.57%. CoCo 3 instruction counts and frame hashes were unchanged. | Rejected; fewer instructions did not translate into lower CPU time. |
| Batch GIME input-line edge updates | The changed-only edge-state variant passed an exhaustive input/state comparison and all core tests. On three Auto-selected CoCo 3 titles, three alternating pairs increased host instructions 0.13% and CPU time 5.0%; frame hashes matched. A combined-state variant also increased instructions. | Rejected; both variants added work on the target workload. |
