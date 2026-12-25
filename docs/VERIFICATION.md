# Verification record

Date: 2026-12-25
Scope: standalone `dt2-base-expander` 0.2.0 package on official core-dt2 1.2,
migrated from the former `advanced-sequencer-base` 0.1.2 in
`dt2-advanced-sequencer`. The shared block registry/ABI and compiled code are
unchanged; the mod id, version and TELOS title are new.

## Inputs and toolchain

| Input | Value |
|---|---|
| Stock firmware | `Digitakt_II_OS1.17.syx`, 1,882,016 bytes, SHA-256 `26c22f6652625ac2cfd47f7ee970d388ed8b6427dae3563c0a6a2f2d334350d5` |
| Elekloader | v0.12.1, commit `fc371e30e31bae089ac869bcb82df07548e3c55e` |
| Core package | official `core-dt2 1.2`, SHA-256 `c567e4583a2789573ec82574387755992ad08a444acd8d1d1fb8d8709410861b` |
| TELOS package | official `telos-0.4-dt2-1.17.elemod`, 216,577 bytes, SHA-256 `8f1f0f29abe9fbec0cd24721ac19f3e2067f75e1831d516d0c16325bab4f8f0a` |
| Compiler | `m68k-elf-gcc (GCC) 16.2.0` |
| Linker | `GNU ld (GNU Binutils) 2.47.20260726` |
| Build environment | Docker image `modwerk-source-tools:latest` (Python 3.12.3) |

Build command:

```sh
python3 build.py --stock /path/to/Digitakt_II_OS1.17.syx
```

## Package

- `dt2-base-expander-0.2.0.elemod`: 35,786 bytes, SHA-256
  `b3a460fbbec955b7517d97e86e5349ea9dfc0ade07dc8a117342fd6737245ce1`
  - `.run` 7,100, `.fast` 0, `.bss` 33,272
  - 4 sites, 182 relocations, imports nothing
  - TELOS title: `BASE-XPAND`
  - mod id: `dt2-base-expander`, version `0.2.0`

Lint result:

```text
OK: dt2-base-expander 0.2.0 (format 2) for Digitakt II 1.17: 4 sites,
    sections {'.run': 7100, '.bss': 33272}, imports none
OK: links as core 1.2 > dt2-base-expander 0.2.0; RAM 46772 of 262144 bytes,
    fast SRAM 0 of 3840
```

## Migration and compatibility

- Files migrated from `dt2-advanced-sequencer/mods/advanced-sequencer-base`
  to this repository as `mods/dt2-base-expander/`.
- Mod id changed from `advanced-sequencer-base` to `dt2-base-expander`;
  version is `0.2.0`; TELOS title is `BASE-XPAND`.
- Exported symbols and block ABI (`core_blocks_*`, `poc_mram_*`, `asq-blocks.h`,
  `asq/core.h`, `BDIR` project directory) are unchanged, so consuming modules
  only need their `requires` entry and build pin updated.
- The 0.2.5-experimental build of `advanced-sequencer` used the former package
  id and remains published in its own historical release.

## TELOS check

Elekloader `telos_ready` against the TELOS 0.4 core 1.2 image with this
package and the migrated module package:

```text
digitakt-mk2 1.17: 2 mods: 1 loads, 1 loads-with, 0 needs-flashed, 0 refused
dt2-base-expander 0.2.0               loads
advanced-sequencer 0.2.6-experimental loads-with (with dt2-base-expander)
```

## Emulator

The migrated `advanced-sequencer` 0.2.6-experimental image
(`build/out/dt2-advanced-sequencer.syx`, 1,958,304 bytes, SHA-256
`db5fb96aa0803a4bb6f55d0992cef47aef110293b33fa0fca2a9b25de19e50f2`) is
byte-identical to the hardware-tested 0.2.5 image; it boots through
`tools/emu/run.py` on DSP-enabled `dt2-dsp-card` to `phase=ready`,
`main_ui_reached=True`, `dsp=sharc`. See the consuming project's
`docs/VERIFICATION.md` for the grid/audio regression probes.

## Hardware

- **dt2-base-expander 0.2.0** — no separate hardware test yet for the renamed
  package id/TELOS title. The compiled base code is the same as
  `advanced-sequencer-base 0.1.2`, which passed hardware testing as part of
  `advanced-sequencer` 0.2.5-experimental on 2026-12-24 (image
  `db5fb96a…`). Emulator/linker checks are not hardware proof.

## Limits

- **TELOS:** Digitakt II TELOS 0.4 is marked beta in Elekloader's docs. The
  full store upload/boot workflow was exercised in the emulator on 0.2.3;
  the migration passes `telos_ready`. The DT2 tick rate and wall-clock
  duration of TELOS's 300-tick crash guard remain unmeasured by TELOS.
- **Reproducibility:** package hashes depend on source bytes (including
  comments/embedded source hashes) and the pinned toolchain; a different
  compiler may produce different package bytes.
