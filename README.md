# rfcli

A command-line tool for controlling both halves of the RF signal chain on
a ZCU208: the reference clock chips (LMK04828 + two LMX2594, on the CLK104
add-on card, via Xilinx's `xrfclk` driver) and the RF Data Converter tiles
themselves (via Xilinx's `xrfdc` driver — NCO/mixer, decimation/
interpolation, and which of the device's ADC/DAC channels are actually
enabled in your bitstream).

These are genuinely separate drivers with separate init paths — `xrfclk`
talks I2C/SPI through the CLK104's bridge chip and needs a `--gpio` value
for the mux; `xrfdc` is memory-mapped and reached through libmetal, no
GPIO involved — so they're two modules under one CLI rather than one
unified abstraction.

## Command structure

```
rfcli clock --gpio <n> <command> [args...]   # xrfclk: the clock chips
rfcli dc [--device-id <n>] <command> ...     # xrfdc: the data converter
```

Both domains are explicit and symmetric on purpose — there's no
unprefixed "default" command set, so which driver a given command talks
to is never ambiguous. `--gpio` only makes sense under `clock` (the SPI
mux); `--device-id` only makes sense under `dc` (which RFdc IP instance).

Argument parsing is built on [p-ranav/argparse][argparse-src] (vendored
as a single header in `third_party/argparse/`, MIT licensed), not a
hand-rolled parser. Two things follow from that:

- **`--gpio`/`--device-id` must come before the subcommand**, not after
  (`rfcli clock --gpio 481 status`, not `rfcli clock status --gpio 481`).
  This is the standard convention for argparse-style subcommand trees —
  the same rule `git -C <path> status` or `docker --context <ctx> ps`
  follow — not a quirk specific to this tool.
- **Help is hierarchical and drills down**: `rfcli --help`, `rfcli dc
  --help`, `rfcli dc nco --help`, and `rfcli dc nco get --help` each show
  only what's relevant at that level, generated from the actual argument
  definitions rather than a hand-maintained wall of text — so it can't
  drift out of sync with what the tool actually accepts.

### Shorthand aliases

A handful of the longer `dc` command names have short aliases, resolved
by a simple token rewrite before argparse ever sees them (this library
doesn't have a native concept of subcommand aliases, only per-argument
ones, so a lookup table applied to argv is the cleanest fit — see
`command_aliases()` in `src/main.cpp`):

| Alias | Canonical |
|---|---|
| `chk` | `check` |
| `mon` | `monitor` |
| `decim` | `decimation` |
| `interp` | `interpolation` |
| `fabdiv` | `fab-clk-div` |
| `fabrate` | `fabric-rate` |
| `nyq` | `nyquist` |
| `cdelay` | `coarse-delay` |
| `cal-mode` | `calibration-mode` |
| `decoder` | `decoder-mode` |
| `vop` | `output-current` (matches the driver's own `XRFdc_SetDACVOP` naming) |
| `thresh` | `threshold` |
| `tstatus` | `tile-status` |
| `bstatus` | `block-status` |
| `up` | `startup` |
| `down` | `shutdown` |

Both forms work identically (`rfcli dc decim get 0 0` ==
`rfcli dc decimation get 0 0`); the alias just doesn't clutter `--help`'s
subcommand listing (already-short names like `nco`, `pll`, `qmc`, `fifo`,
`mts` aren't aliased — there's nothing to shorten).

### Frequency units

The three frequency-valued arguments (`nco set`'s `freq-mhz`, `pll set`'s
`ref-clk-mhz`/`sample-rate-mhz`) accept an optional unit suffix —
`hz`/`khz`/`mhz`/`ghz`, case-insensitive — instead of a bare MHz number:

```sh
rfcli dc nco set adc 0 0 2.4ghz      # same as: rfcli dc nco set adc 0 0 2400
rfcli dc nco set adc 0 0 938khz      # same as: rfcli dc nco set adc 0 0 0.938
rfcli dc nco set adc 0 0 -2.4ghz     # negative values work too
```

This is purely a CLI-input convenience, not a driver capability: every
frequency field in `xrfdc.h` (`XRFdc_Mixer_Settings.Freq`,
`XRFdc_PLL_Settings.RefClkFreq`/`SampleRate`, `XRFdc_DynamicPLLConfig`'s
`RefClkFreq`/`SamplingRate` parameters) is a plain `double` with no
unit-aware type — Xilinx's own convention, confirmed by the header's
changelog comments (`"Updated max VCO to 13108MHz"`,
`"minimum Ref clock value to 102.40625MHz"`), is that these doubles are
always read as MHz. A bare number (no suffix) is still interpreted as
MHz, so nothing that worked before this changes.

The conversion happens as a token rewrite over argv *before* argparse
parses anything (see `frequency_token_to_mhz()` in `src/main.cpp`), not
inside a custom argument type — a suffixed value like `-2.4ghz` isn't
valid floating-point grammar, and more importantly, argparse's own
tokenizer only recognizes a leading `-` as "this is a negative number"
when the entire remainder is a strict decimal literal; `-2.4ghz` would
otherwise be misread as an attempted flag. Rewriting to a bare number
first means argparse only ever sees something its own (correct)
negative-number handling already covers.

[argparse-src]: https://github.com/p-ranav/argparse

## Clock commands (`xrfclk`)

Wraps `XRFClk_Init`, `XRFClk_WriteReg`/`ReadReg`,
`XRFClk_SetConfigOnOneChipFromConfigId`/`SetConfigOnAllChipsFromConfigId`
(see [Xilinx/embeddedsw][xrfclk-src]):

- `status` / `monitor` — PLL lock status for the LMK and both LMX2594s
- `read` / `write` — raw register access, addressed the same way TICS Pro
  / the register maps in your BSP's `xrfclk_LMK_conf.h`/`xrfclk_LMX_conf.h`
  address them
- `set-one` / `set-all` — load a pre-generated clock configuration (built
  into your BSP from TICS Pro-exported register files) onto one or all
  three chips
- `preset list` / `preset apply` — the same, via a human-readable name you
  maintain in a small text file, since `xrfclk` itself has no concept of
  a "name" for a config id

All of these need `--gpio <n>` (see "Finding your GPIO id" below).

## Data converter commands (`xrfdc`, `rfcli dc ...`)

Wraps Xilinx's `XRFdc` driver (see [Xilinx/embeddedsw][xrfdc-src]; init
sequence, field names, and the Multi-Tile Sync flow below are taken
directly from the Linux-targeted `xrfdc_read_write_example.c` and
`xrfdc_mts_example.c`, and from `xrfdc.h` itself, not guessed). These
commands don't need `--gpio`; use `--device-id <n>` instead if you have
more than one RFdc instance in your design (default `0`).

**Every get/set pair follows the same shape**: `<command> get <args...>`
reads, `<command> set <args...> <value...>` writes. (Earlier versions of
this tool used argument-count to distinguish get/set for some commands
and an explicit verb for others — that inconsistency is fixed now; every
command works the same way.)

#### Channels & status
- `channels` — enumerates every (tile, block) slot across the device's 4
  tiles × 4 blocks, for both ADC and DAC, and reports which are actually
  enabled in this bitstream. Direct answer to "how many channels are
  enabled" — 4, 8, or 16 is a property of your RF Data Converter IP
  configuration, not something this tool assumes.
- `block-status <adc|dac> <tile> <block>` — per-block FIFO/data-path
  clock status (`XRFdc_GetBlockStatus`).
- `check` (or `chk`) — runs full system health & diagnostic checks across FPGA manager bitstream state, devicetree xrfds driver binding, UIO node availability, reference clock lock status (`xrfclk`), and RFDC tile startup states (`xrfdc`). Domain-specific variants `rfcli clock check` and `rfcli dc check` inspect individual subsystems.
- `tile-status` — per-tile enable/state/PLL for all 8 tiles at once
  (`XRFdc_GetIPStatus`).

#### Tile lifecycle
- `startup`/`shutdown`/`reset <adc|dac> <tile|all>` — `XRFdc_StartUp`/
  `Shutdown`/`Reset`. `all` targets every tile of that type at once
  (`XRFDC_SELECT_ALL_TILES`), matching the driver's own convention.

#### Tile PLL
- `pll get <adc|dac> <tile>` — lock status, clock source, and (if using
  the internal PLL) reference/sample rate and divider readback in one call
  (`XRFdc_GetClockSource`/`GetPLLLockStatus`/`GetPLLConfig`).
- `pll set <adc|dac> <tile> <internal|external> <ref-clk-mhz> <sample-rate-mhz>`
  — `XRFdc_DynamicPLLConfig`.

#### Mixer & data path
- `nco get/set <adc|dac> <tile> <block> [<freq-mhz>]` — NCO frequency.
  Setting is read-modify-write: only the frequency field changes, mixer
  type/mode/phase/event-source are left exactly as configured (in
  particular this does not force immediate-apply, so a channel set up for
  SYSREF-synchronized updates stays that way).
- `decimation get/set <tile> <block> [<factor>]` (ADC only) /
  `interpolation get/set <tile> <block> [<factor>]` (DAC only) — factor is
  `0` (off) or one of `1/2/3/4/5/6/8/10/12/16/20/24/40`
  (`XRFDC_INTERP_DECIM_*`, the full set, not just powers of two).
- `fifo get/set <adc|dac> <tile> [<0|1>]` — tile-level FIFO enable
  (`XRFdc_SetupFIFO`/`GetFIFOStatus`) — distinct from `block-status`'s
  per-block FIFO flag readback above.
- `fab-clk-div get/set <adc|dac> <tile> [<divisor>]` — fabric clock
  divider, divisor one of `1/2/4/8/16`.
- `fabric-rate get/set <adc|dac> <tile> <block> [<words>]` — fabric valid
  words/cycle (`XRFdc_{Get,Set}Fab{Wr,Rd}VldWords`, dispatched by type).

#### Calibration & signal integrity
- `nyquist get/set <adc|dac> <tile> <block> [<odd|even>]`.
- `qmc get <adc|dac> <tile> <block>` / `qmc set <adc|dac> <tile> <block>
  <gain-en:0|1> <gain> <phase-en:0|1> <phase> <offset>` — gain/phase/offset
  correction. Setting is read-modify-write on those five fields only;
  `EventSource` is preserved.
- `coarse-delay get/set <adc|dac> <tile> <block> [<delay>]` — same
  read-modify-write treatment of `EventSource`.
- `calibration-mode get/set <tile> <block> [<0|1|2>]` (ADC only, `0`=auto).
- `inv-sinc get/set <tile> <block> [<mode>]` (DAC only, second-Nyquist-zone
  inverse-sinc filter).
- `threshold get <tile> <block> <0|1>` / `threshold set <tile> <block>
  <0|1> <under> <over>` (ADC only) — the IP has two independent threshold
  detectors per block; to update both, call `set` twice.
- `decoder-mode get/set <tile> <block> [<1|2>]` (DAC only, `1`=max-snr,
  `2`=max-linearity).
- `output-current get/set <tile> <block> [<microamps>]` (DAC only,
  `XRFdc_GetOutputCurr`/`SetDACVOP`). The `set` side's unit (microamps) is
  inferred from the driver's own parameter name (`uACurrent`), not from a
  doc string — verify against PG269 before relying on the exact range.

#### Multi-Tile Synchronization
- `mts sync <adc|dac> <tiles-mask-hex> <ref-tile>` — runs
  `XRFdc_MultiConverter_Init` + `XRFdc_MultiConverter_Sync` for the given
  tile group (bitmask, e.g. `3` = tiles 0 and 1) against a reference tile,
  and reports per-tile latency/offset plus any decoded failure flags
  (`TIMEOUT`, `MARKER_MISM`, `DTC_INVALID`, etc.) if it didn't succeed.
- `mts enabled <adc|dac> <tile>` — `XRFdc_GetMTSEnable`.

[xrfclk-src]: https://github.com/Xilinx/embeddedsw/tree/master/XilinxProcessorIPLib/drivers/board_common/src/rfclk
[xrfdc-src]: https://github.com/Xilinx/embeddedsw/tree/master/XilinxProcessorIPLib/drivers/rfdc

## Building

CMake is the canonical build system. The `Makefile` is a thin convenience
wrapper that forwards the familiar targets to `cmake`/`ctest` — use whichever
you prefer.

### Using CMake

```sh
# Against the real board (Yocto/PetaLinux cross build)
cmake -S . -B build -DCMAKE_TOOLCHAIN_FILE=<your-sdk-toolchain.cmake>
cmake --build build

# On dev host with mock backends
cmake -S . -B build -DRFCLI_USE_MOCK_BACKENDS=ON
cmake --build build
ctest --test-dir build            # runs the selftest + check-command output test

# Install (default prefix /usr/local)
cmake --install build
```

### Using GNU Make (wrapper)

```sh
# Real hardware build (links -lxrfclk -lxrfdc -lmetal)
make

# Host mock build (for testing without hardware or cross sysroot)
make USE_MOCK=1

# Build the mocks and run the test suite
make test

# Install to destination (default /usr/local/bin)
sudo make install
```

The wrapper picks the Ninja generator when it is available and accepts
`BUILD_DIR`, `PREFIX`, and `GENERATOR` overrides; run `make help` for the
full list.

This links `-lxrfclk -lxrfdc -lmetal` and expects `xrfclk.h`/`xrfdc.h` on
the sysroot include path. All three normally come from BSP-provided
recipes (`xrfclk`, `xrfdc`/`rfdc`, `libmetal` in your `meta-xilinx-tools`/
BSP layer set — exact names have moved around between PetaLinux releases,
so check `bitbake-layers show-recipes '*rfclk*'` / `'*rfdc*'` /
`'*metal*'` against your own layers). See `recipes/rfcli_1.0.bb` for a
starting-point recipe.

If `xrfclk.h`/`libxrfclk` aren't available, `xrfclk_compat.hpp` falls back
to declarations mirroring the public ABI of the non-ZCU111 `xrfclk` driver
(the CLK104 boards — ZCU208, ZCU216). Treat that fallback as a stopgap for
prototyping, not a substitute for the real BSP header: if your BSP's
`xrfclk.h` has drifted from what's declared there, the real header wins
every time it's reachable.

There is **no equivalent fallback for `xrfdc`** (`rfdc_compat.hpp` just
detects whether the real header is present). `XRFdc` is a large opaque
instance struct owned entirely by the driver; faking a same-sized
replacement without seeing the real definition would compile but not
actually be ABI-compatible with `libxrfdc`, which is worse than not
compiling at all. `src/rfdc_controller.cpp` is only built when
`xrfdc.h` is genuinely on the include path — otherwise use the mock
backend below for host-side work.

### On your dev host, without hardware

```sh
make USE_MOCK=1
make test
./build/rfcli clock --gpio 481 status # gpio value is ignored by the mock
./build/rfcli dc channels
```

This links in-memory mocks of both drivers (`mock/mock_xrfclk.cpp`,
`mock/mock_rfdc_controller.cpp`) so you can build and exercise the CLI's
argument handling, presets, and register packing/masking logic without a
cross toolchain or the board. The `xrfdc` mock is a plain C++ simulation
of `RfdcController`'s interface (see above for why it can't mirror the
real driver's ABI) with a default 8-channel-like layout (tiles 0-3, blocks
0-1 enabled for both ADC/DAC).

Note both mocks' state lives in the process, and each `rfcli` invocation
is a fresh process — so unlike real hardware, `write`/`set-nco`/etc. in
one invocation won't be visible to a `read`/`get` in the next. Real
hardware doesn't have this limitation (the chips/tiles hold state
independently of any userspace process). `tests/selftest.cpp` exercises
both controllers' logic within a single process instead, which is what
actually validates the packing/masking/lookup code.

## Finding your GPIO id

`XRFClk_Init(gpio_id)` needs the Linux GPIO number backing the
`axi_gpio_spi_mux` IP block in your bitstream — this GPIO drives the mux
that routes SPI reads/writes to the right clock chip on the CLK104.

This is bitstream-specific, and the value Xilinx's own example
apps (`rfsoc.c`, `xrfclk_example_app.c`) hardcode has been wrong before —
a [known issue][gpio-issue] found the shipped ZCU216 value pointed at the
wrong gpiochip, and the same report flagged the ZCU208 value as
unconfirmed. Don't copy a number from an example; derive it for your own
build:

1. Find the base address of `axi_gpio_spi_mux` in your Vivado block
   design's address map (Window > Address Editor).
2. On the target, match it against the gpiochip labels:
   ```sh
   for f in /sys/class/gpio/gpiochip*/label; do echo "$f: $(cat "$f")"; done
   ```
3. The gpiochip number is your `--gpio` value.

[gpio-issue]: https://github.com/Xilinx/embeddedsw/issues/284

## Preset file format

Clock preset configuration uses a JSON file format.

```json
{
  "presets": {
    "adc_dac_491p52_mhz": {
      "description": "491.52 MHz sampling clock reference for ADC and DAC tiles",
      "lmk_index": 0,
      "lmx1_index": 0,
      "lmx2_index": 1
    },
    "adc_dac_245p76_mhz": {
      "description": "245.76 MHz reference clock",
      "lmk_index": 1,
      "lmx1_index": 2,
      "lmx2_index": 3
    }
  }
}
```

The numbers (`lmk_index`, `lmx1_index`, `lmx2_index`) are config ids — indices into the arrays your BSP's
`xrfclk_LMK_conf.h`/`xrfclk_LMX_conf.h` were built with, i.e. the order of
the TICS Pro-exported register files at BSP build time. There's no
runtime way to recover a human name for a given id, so this mapping is
something you maintain by hand: run `set-all` against known-good ids once
per frequency plan you use, confirm lock with `status`, and record the
result here alongside an optional human-readable `description`.

## Layout

```
CMakeLists.txt                     canonical build system
Makefile                           thin convenience wrapper around cmake/ctest
clocks.json                        example JSON clock preset configuration file
third_party/
  argparse/argparse.hpp            vendored p-ranav/argparse (MIT, single header)
  reflect_cpp/                     getml/reflect-cpp reflection library (MIT)
include/rfcli/
  xrfclk_compat.hpp      real-or-fallback declarations for the xrfclk C API
  clock_controller.hpp   C++ wrapper: register packing, config loading, lock status
  preset_table.hpp       name -> config-id mapping file loader
  rfdc_compat.hpp        real-xrfdc.h detection only (no fallback, see above)
  rfdc_controller.hpp    C++ wrapper: channels, tile lifecycle, PLL, mixer/data
                         path, calibration, MTS -- one interface, PIMPL'd so
                         real vs mock backend is an implementation detail
src/
  main.cpp                       CLI argument parsing and command dispatch
  clock_controller.cpp
  preset_table.cpp
  rfdc_controller.cpp             hardware backend: init, channels, mixer/NCO,
                                   decimation/interpolation, block status
  rfdc_controller_impl.hpp        shared Impl struct + helpers for the
                                   real-backend files below (not public)
  rfdc_controller_lifecycle.cpp    tile startup/shutdown/reset, tile
                                         status, PLL
  rfdc_controller_calibration.cpp  nyquist, QMC, coarse delay, cal mode,
                                         inv-sinc, threshold, decoder mode,
                                         output current
  rfdc_controller_datapath.cpp     FIFO enable, fabric clock divider,
                                         fabric rate
  rfdc_controller_mts.cpp          Multi-Tile Synchronization
mock/
  mock_xrfclk.cpp          in-memory xrfclk mock for host builds/tests
  mock_rfdc_controller.cpp in-memory xrfdc mock (independent C++ impl, not
                            ABI-matched, covers every RfdcController method)
tests/
  selftest.cpp            in-process regression test against both mocks
  check_output.sh         end-to-end test of the `check` command output
recipes/
  rfcli_1.0.bb             example Yocto recipe
```
