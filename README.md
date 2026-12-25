# dt2-base-expander for the Digitakt II

Elekloader-native format-2 shared base module for Digitakt II OS 1.17
modules, built against official **core-dt2 1.2** and loadable from **TELOS**
as `BASE-XPAND`.

`dt2-base-expander` owns the generic per-pattern block registry
(`core_blocks_register`), pattern-tail adoption and reservation, stock loader
staging, stock row index/chain/bitmap rebuild (`core_blocks_rebuild_rows`),
the `BDIR` project directory contributed to official `core_projdata`, the
pattern lifecycle and the note-pool mirror (`poc_mram_mark` /
`poc_mram_sync`).

Its four hook sites are the stock project-created, pattern-init,
pattern-loader-pre and pattern-loader-post entries. It imports nothing and
exports the shared `core_blocks_*` / `poc_mram_*` ABI used by Advanced
Sequencer and the External FX modules.

## Contents

```text
mods/dt2-base-expander/     shared base: block registry, BDIR, lifecycle,
                            loader staging, row rebuild, note-pool mirror
build.py                    pinned Elekloader build wrapper
docs/VERIFICATION.md        build, lint and TELOS evidence
tools/                      local Elekloader checkout and core package
                            (ignored; see Requirements)
```

## Requirements

- **Stock firmware**: a legally obtained `Digitakt_II_OS1.17.syx` (1,882,016
  bytes, SHA-256
  `26c22f6652625ac2cfd47f7ee970d388ed8b6427dae3563c0a6a2f2d334350d5`). It is
  not included.
- **Elekloader v0.12.1** checkout at `tools/elekloader`, commit
  `fc371e30e31bae089ac869bcb82df07548e3c55e`:

  ```sh
  git clone --depth 1 --branch v0.12.1 \
    https://github.com/elekloader/elekloader.git tools/elekloader
  ```

- **Official core-dt2 1.2** package at `tools/core/core-dt2-1.2.elemod`,
  SHA-256
  `c567e4583a2789573ec82574387755992ad08a444acd8d1d1fb8d8709410861b`:

  ```sh
  mkdir -p tools/core
  curl -fsSL -o tools/core/core-dt2-1.2.elemod \
    https://github.com/elekloader/elekloader/releases/download/v0.12.1/core-dt2-1.2.elemod
  ```

- **Toolchain**: Python 3.10+ and an `m68k-elf-` cross toolchain (tested with
  GCC 16.2.0 and binutils 2.47). If `m68k-elf-gcc` is not on `PATH`,
  `build.py` reruns itself in Docker with `BE_TOOLCHAIN_IMAGE` (default
  `modwerk-source-tools:latest`).

## Build

From the repository root:

```sh
python3 build.py --stock /path/to/Digitakt_II_OS1.17.syx
```

The wrapper builds the `dt2-base-expander-0.2.0.elemod` package and lints it
against official core 1.2. Use `--out DIR` to change the output directory
(`build/out` by default).

Outputs in `build/out/` with the pinned inputs above:

| File | Bytes | SHA-256 |
|---|---:|---|
| `dt2-base-expander-0.2.0.elemod` | 35,786 | `b3a460fbbec955b7517d97e86e5349ea9dfc0ade07dc8a117342fd6737245ce1` |

The package has `.run` 7,100 bytes, `.fast` 0, `.bss` 33,272 bytes, 4 sites
and 182 relocations, imports nothing, and its TELOS title is `BASE-XPAND`.

## TELOS

The package is **TELOS-ready** for Digitakt II OS 1.17 with official
core-dt2 1.2 + TELOS 0.4. It loads on its own and is required by modules that
use the shared block registry, including `advanced-sequencer` and the External
FX modules. TELOS displays it as `BASE-XPAND`.

1. Flash once a build with core-dt2 1.2 + TELOS 0.4:
   `telos-0.4-dt2-1.17.elemod` (SHA-256
   `8f1f0f29abe9fbec0cd24721ac19f3e2067f75e1831d516d0c16325bab4f8f0a`):

   ```sh
   PYTHONPATH=tools/elekloader python3 -m elekloader.patch \
     --stock /path/to/Digitakt_II_OS1.17.syx \
     --mod tools/core/core-dt2-1.2.elemod \
     --mod /path/to/telos-0.4-dt2-1.17.elemod \
     --out build/telos/dt2-telos-0.4-core1.2.syx --version TL04
   ```

2. Send this package and the module package that needs it to the unit's TELOS
   store, then restart. Switch them in `SETTINGS > MODS (TELOS)`.

   TELOS arms its store crash guard (`ARMD`, store sector 16) on every boot
   that links mods and clears it after 300 ticks. Restarting before it clears
   leaves the guard set; the next boot deliberately links nothing once and
   shows enabled rows as `+ON`, then the following boot loads normally. This
   is TELOS's one-safe-boot guard, not a module refusal (`E<n>`).

## Verification

Current build: `dt2-base-expander` `0.2.0` on official core-dt2 1.2.
Emulator/link checks: `dt2-base-expander` loads on its own, and
`advanced-sequencer` `0.2.6-experimental` reports `loads-with` it in
`telos_ready`. `elekloader.lint` reports the package links cleanly against
core 1.2 and has 4 sites, 182 relocations and no imports.

**Hardware note:** the same base code ran on hardware as the former
`advanced-sequencer-base 0.1.2` package in the 0.2.5-experimental test on
2026-12-24. The renamed `dt2-base-expander 0.2.0` package has not yet been
tested separately on hardware; the emulator and linker checks above are not
hardware proof.

See [docs/VERIFICATION.md](docs/VERIFICATION.md) for the full record and
hashes.

## License

GPL-2.0-or-later. See `LICENSE` and `NOTICE`. Digitakt, Digitakt II and
Elektron are trademarks of Elektron Music Machines; this project is not
affiliated with or endorsed by Elektron. Modified firmware is not an official
Elektron update; flashing is at your own risk. Keep a stock firmware file to
restore the unit.
