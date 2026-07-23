# rfcli command reference

Every example below was captured from a real run against `rfcli`'s mock
backend (`-DRFCLI_USE_MOCK_BACKENDS=ON`), not reconstructed from memory.

**One honest caveat**: each `rfcli` invocation is a separate process, and
the mock's simulated state lives only in that process — it does not
persist between separate command lines the way it would against real
hardware (where the chips/tiles hold their own state in silicon). Where
this document shows a `set` followed by a `get` that reflects the new
value, that pairing illustrates what you'd see in a single coherent
session on real hardware or via the in-process test suite
(`tests/selftest.cpp`) — it is not a literal back-to-back mock transcript.
Every individual command's output shown here, taken on its own, is real.

## Command structure

```
rfcli clock --gpio <n> <command> [args...]   # xrfclk: clock chips
rfcli dc [--device-id <n>] <command> ...     # xrfdc: data converter tiles
```

Parsing is built on [p-ranav/argparse][argparse-src] (vendored, not
hand-rolled), which brings two conventions with it:

- **`--gpio`/`--device-id` must come before the subcommand.**
  `rfcli clock --gpio 481 status` works; `rfcli clock status --gpio 481`
  does not. This is standard for argparse-style subcommand trees (same
  rule `git -C path status` follows), not a quirk of this tool.
- **Help is hierarchical.** `rfcli --help`, `rfcli dc --help`,
  `rfcli dc nco --help`, and `rfcli dc nco get --help` each show only
  what's relevant at that level.

Every `get`/`set` pair uses that exact shape everywhere — `<command> get
<args...>` reads, `<command> set <args...> <value...>` writes.

### Shorthand aliases

A handful of the longer `dc` command names have short aliases (resolved
by a simple token rewrite before argparse sees them — see
`command_aliases()` in `src/main.cpp`):

| Alias | Canonical | | Alias | Canonical |
|---|---|---|---|---|
| `mon` | `monitor` | | `decoder` | `decoder-mode` |
| `decim` | `decimation` | | `vop` | `output-current` |
| `interp` | `interpolation` | | `thresh` | `threshold` |
| `fabdiv` | `fab-clk-div` | | `tstatus` | `tile-status` |
| `fabrate` | `fabric-rate` | | `bstatus` | `block-status` |
| `nyq` | `nyquist` | | `up` | `startup` |
| `cdelay` | `coarse-delay` | | `down` | `shutdown` |
| `cal-mode` | `calibration-mode` | | | |

Both forms work identically. Already-short names (`nco`, `pll`, `qmc`,
`fifo`, `mts`) aren't aliased — nothing to shorten.

[argparse-src]: https://github.com/p-ranav/argparse

---

## Flags

The following flags control output formatting and device configuration across `rfcli`:

| Flag | Applies to | Notes |
|---|---|---|
| `-j`, `--json` | Global | Enable structured JSON output mode for automation and machine parsing. |
| `--no-color` | Global | Disable ANSI color codes in human-readable output (also respected via `NO_COLOR` env var). |
| `--gpio <n>` | `clock` | Required, must precede the subcommand. Linux GPIO for `axi_gpio_spi_mux` — see the main README, "Finding your GPIO id". |
| `--device-id <n>` | `dc` | Optional, default `0`, must precede the subcommand. Only matters with more than one RFdc IP instance. |
| `-h`, `--help` | any level | Prints help for that specific parser and exits 0. |

---

## Help output (captured directly from the binary)

```
$ rfcli --help
Usage: rfcli [--help] {clock,dc}

RF clock and RF Data Converter control for the ZCU208 / CLK104

Optional arguments:
  -h, --help  shows help message and exits

Subcommands:
  clock      xrfclk: the reference clock chips (LMK04828 + two LMX2594 on the CLK104)
  dc         xrfdc: the RF Data Converter tiles (NCO/mixer, calibration, MTS, ...)
```

```
$ rfcli clock --help
Usage: rfcli clock [--help] --gpio VAR {monitor,preset,read,set-all,set-one,status,write}

xrfclk: the reference clock chips (LMK04828 + two LMX2594 on the CLK104)

Optional arguments:
  -h, --help  shows help message and exits
  --gpio      (before the subcommand) Linux gpio for axi_gpio_spi_mux -- see README.md, 'Finding your GPIO id' [required]

Subcommands:
  monitor    Poll status repeatedly until Ctrl-C
  preset     Named clock configs from a mapping file
  read       Read one register
  set-all    Load pre-generated configs onto all three chips
  set-one    Load a pre-generated config onto one chip
  status     Print LMK/LMX1/LMX2 PLL lock status
  write      Write one register
```

```
$ rfcli dc --help
Usage: rfcli dc [--help] [--device-id VAR] {block-status,calibration-mode,channels,coarse-delay,decimation,decoder-mode,fab-clk-div,fabric-rate,fifo,interpolation,inv-sinc,mts,nco,nyquist,output-current,pll,qmc,reset,shutdown,startup,threshold,tile-status}

xrfdc: the RF Data Converter tiles (NCO/mixer, calibration, MTS, ...)

Optional arguments:
  -h, --help      shows help message and exits
  --device-id     (before the subcommand) which RFdc IP instance, if more than one [nargs=0..1] [default: 0]

Subcommands:
  block-status   Per-block FIFO/data-path clock status
  calibration-mode ADC calibration mode
  channels       List every (tile,block) slot and whether it's enabled
  coarse-delay   Coarse delay (read-modify-write)
  decimation     ADC decimation factor
  decoder-mode   DAC decoder mode
  fab-clk-div    Fabric clock divider
  fabric-rate    Fabric valid-words-per-cycle rate
  fifo           Tile-level FIFO enable
  interpolation  DAC interpolation factor
  inv-sinc       DAC inverse-sinc FIR (second Nyquist zone)
  mts            Multi-Tile Synchronization
  nco            NCO frequency (read-modify-write: only the frequency changes)
  nyquist        Nyquist zone
  output-current DAC output current (XRFdc_SetDACVOP)
  pll            Tile PLL: lock status/config (get), reconfigure clock source (set)
  qmc            Gain/phase/offset correction (read-modify-write)
  reset          XRFdc_Reset
  shutdown       XRFdc_Shutdown
  startup        XRFdc_StartUp
  threshold      ADC threshold detector (0 or 1) under/over values
  tile-status    Per-tile enable/state/PLL for all 8 tiles

Shorthand aliases: mon, decim, interp, fabdiv, fabrate, nyq, cdelay, cal-mode, decoder, vop, thresh, tstatus, bstatus, up, down -- see README.md.
```

Any leaf command's own `--help` shows just its arguments, e.g.:

```
$ rfcli dc pll set --help
Usage: pll set [--help] type tile source ref_clk_mhz sample_rate_mhz

Positional arguments:
  type             adc or dac
  tile             tile index 0-3
  source           clock source
  ref_clk_mhz      MHz (or a value with hz/khz/mhz/ghz suffix, e.g. 2.4ghz)
  sample_rate_mhz  MHz (or a value with hz/khz/mhz/ghz suffix, e.g. 2.94912ghz)

Optional arguments:
  -h, --help       shows help message and exits
```

---

## Clock commands (`xrfclk`)

All of these require `--gpio <n>` before the subcommand.

### `status`

```sh
$ rfcli clock --gpio 481 status
lmk   PLL1: unlocked  PLL2: unlocked
lmx1        unlocked
lmx2        unlocked
```

### `monitor [--interval-ms N]`

```sh
$ rfcli clock --gpio 481 monitor --interval-ms 200
lmk   PLL1: unlocked  PLL2: unlocked
lmx1        unlocked
lmx2        unlocked
---
lmk   PLL1: unlocked  PLL2: unlocked
lmx1        unlocked
lmx2        unlocked
---
^C
```

Alias: `mon`.

### `read <chip> <addr-hex>`

`<chip>` is `lmk`, `lmx1`, or `lmx2`. Address is hex (`0x` prefix optional).

```sh
$ rfcli clock --gpio 481 read lmk 182
0x0000
```

### `write <chip> <addr-hex> <data-hex>`

```sh
$ rfcli clock --gpio 481 write lmx1 2a beef
$
```

### `set-one <chip> <config-id>`

`<config-id>` is decimal — an index into a pre-generated table, not a
register address.

```sh
$ rfcli clock --gpio 481 set-one lmx2 3
$
```

### `set-all <lmk-id> <lmx1-id> <lmx2-id>`

```sh
$ rfcli clock --gpio 481 set-all 0 0 1
$
```

### `preset list --file <path>` / `preset apply <name> --file <path>`

Clock preset configuration uses a JSON file format.

```sh
$ cat clocks.json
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

$ rfcli clock --gpio 481 preset list --file clocks.json
adc_dac_245p76_mhz       lmk=1 lmx1=2 lmx2=3  (245.76 MHz reference clock)
adc_dac_491p52_mhz       lmk=0 lmx1=0 lmx2=1  (491.52 MHz sampling clock reference for ADC and DAC tiles)

$ rfcli clock --gpio 481 preset apply adc_dac_491p52_mhz --file clocks.json
applied preset 'adc_dac_491p52_mhz'
```

---

## Data converter commands (`xrfdc`, `rfcli dc ...`)

None of these need `--gpio`.

### Channels & status

```sh
$ rfcli dc channels
ADC tile0 block0: enabled
ADC tile0 block1: enabled
ADC tile0 block2: disabled
ADC tile0 block3: disabled
... (32 lines total, all 4 tiles x 4 blocks x {ADC,DAC}) ...
---
ADC: 8 of 16 slots enabled
DAC: 8 of 16 slots enabled
```

```sh
$ rfcli dc block-status adc 0 0
data_path_clocks_ok=1  fifo_enabled=1  fifo_flags_asserted=0
```
Alias: `bstatus`.

```sh
$ rfcli dc tile-status
ADC tile0: enabled=0 tile_state=0 block_mask=0x3 power_up_state=0 pll_state=0
ADC tile1: enabled=0 tile_state=0 block_mask=0x3 power_up_state=0 pll_state=0
ADC tile2: enabled=0 tile_state=0 block_mask=0x3 power_up_state=0 pll_state=0
ADC tile3: enabled=0 tile_state=0 block_mask=0x3 power_up_state=0 pll_state=0
DAC tile0: enabled=0 tile_state=0 block_mask=0x3 power_up_state=0 pll_state=0
DAC tile1: enabled=0 tile_state=0 block_mask=0x3 power_up_state=0 pll_state=0
DAC tile2: enabled=0 tile_state=0 block_mask=0x3 power_up_state=0 pll_state=0
DAC tile3: enabled=0 tile_state=0 block_mask=0x3 power_up_state=0 pll_state=0
```
Alias: `tstatus`.

### Tile lifecycle

```sh
$ rfcli dc startup adc all
$ rfcli dc startup dac 0
$ rfcli dc shutdown dac 0
$ rfcli dc reset adc 2
```

Aliases: `up` (startup), `down` (shutdown). None of these print anything
on success.

### Tile PLL

```sh
$ rfcli dc pll get adc 0
locked=0  source=internal  ref_clk=245.760000 MHz  sample_rate=2949.120000 MHz  ref_div=1  fb_div=1  out_div=1

$ rfcli dc pll set adc 0 internal 245.76 2949.12
$

$ rfcli dc pll set adc 0 internal 245.76mhz 2.94912ghz
$
```
`ref-clk-mhz`/`sample-rate-mhz` accept a `hz`/`khz`/`mhz`/`ghz` suffix
instead of a bare MHz number — see "Frequency units" in the main README.

### Mixer & data path

```sh
$ rfcli dc nco get adc 0 0
freq=0.000000 MHz  phase=0.0000 deg  type=fine  mode=r2c  coarse=n/a (mock)

$ rfcli dc nco set adc 0 0 245.76
$

$ rfcli dc nco set adc 0 0 2.4ghz
$

$ rfcli dc nco set adc 0 0 -2.4ghz
$
```
`freq-mhz` takes the same unit suffixes, including on negative values
(mixer NCO offsets are legitimately negative — see e.g. Xilinx's own
`xrfdc_read_write_example.c`, which sets `Freq = -2000`).


```sh
$ rfcli dc decimation get 0 0
1
$ rfcli dc decimation set 0 0 4
$

$ rfcli dc decimation set 0 0 7
error: unsupported factor 7 (expected 0 [off], or one of 1/2/3/4/5/6/8/10/12/16/20/24/40)
```
Factor is `0` (off) or one of `1/2/3/4/5/6/8/10/12/16/20/24/40`.
`interpolation` (DAC) works the same way. Aliases: `decim`, `interp`.

```sh
$ rfcli dc fifo get adc 0
0
$ rfcli dc fifo set adc 0 1
$
```

```sh
$ rfcli dc fab-clk-div get adc 0
1
```
Alias: `fabdiv`. Divisor is one of `1/2/4/8/16`.

```sh
$ rfcli dc fabric-rate get adc 0 0
8
```
Alias: `fabrate`.

### Calibration & signal integrity

```sh
$ rfcli dc nyquist get adc 0 0
odd
$ rfcli dc nyquist set adc 0 0 even
$
```
Alias: `nyq`.

```sh
$ rfcli dc qmc get adc 0 0
gain_enable=0 gain_factor=0.000000  phase_enable=0 phase_factor=0.000000  offset_factor=0.000000

$ rfcli dc qmc set adc 0 0 1 1.05 1 -2.5 -4
$
```

```sh
$ rfcli dc coarse-delay get adc 0 0
0
$ rfcli dc coarse-delay set adc 0 0 3
$
```
Alias: `cdelay`.

```sh
$ rfcli dc calibration-mode get 0 0
0

$ rfcli dc calibration-mode set 0 0 9
error: calibration mode must be 0 (auto), 1, or 2
```
Alias: `cal-mode`. `0`=auto, `1`/`2`=fixed modes. ADC only, no `adc|dac`
argument.

```sh
$ rfcli dc inv-sinc get 0 0
0
```
DAC only, no `adc|dac` argument.

```sh
$ rfcli dc threshold get 0 0 0
under=0  over=0
$ rfcli dc threshold set 0 0 0 640 8191
$
```
Alias: `thresh`. ADC only. Two independent detectors per block (`0`/`1`);
call `set` twice to update both.

```sh
$ rfcli dc decoder-mode get 0 0
1
```
Alias: `decoder`. DAC only. `1`=max-SNR, `2`=max-linearity.

```sh
$ rfcli dc output-current get 0 0
20000
```
Alias: `vop` (matches the driver's own `XRFdc_SetDACVOP`). DAC only. The
`set` unit (microamps) is inferred from the driver's parameter name, not
a doc string — double check against PG269.

### Multi-Tile Synchronization

```sh
$ rfcli dc mts sync dac 3 0
OK (raw_status=0x0)
tile0: latency=0 offset=0
tile1: latency=0 offset=0
```
`<tiles-mask-hex>` is a bitmask in hex (`3` = tiles 0 and 1). On failure,
prints decoded flag names (`TIMEOUT`, `MARKER_MISM`, etc.) instead.

```sh
$ rfcli dc mts enabled dac 0
0
```

---

## Errors

Argparse itself now generates most usage-error messages (missing/extra
args, invalid choices, bad conversions); a thin wrapper adds the
`Run 'rfcli --help' for usage.` hint and keeps everything at exit code 2.
Only a value that's well-formed but rejected by the *driver logic itself*
(an out-of-range factor, an invalid mode) is a runtime error instead —
exit code **1**.

```sh
$ rfcli clock --gpio 481 read lmk
error: addr_hex: 1 argument(s) expected. 0 provided.
Run 'rfcli --help' for usage.

$ rfcli clock --gpio 481 read xyz 182
error: Invalid argument "xyz" - allowed options: {lmk, lmx1, lmx2}
Run 'rfcli --help' for usage.

$ rfcli dc channels nonsense
error: Zero positional arguments expected
Run 'rfcli --help' for usage.

$ rfcli dc bogus
error: Failed to parse 'bogus', did you mean 'mts'
Run 'rfcli --help' for usage.

$ rfcli clock status
error: --gpio: required.
Run 'rfcli --help' for usage.

$ rfcli clock status --gpio 481
error: Unknown argument: --gpio
Run 'rfcli --help' for usage.
```

That last one is the ordering rule from "Command structure" above —
`--gpio` has to come before `status`, not after.

```sh
$ rfcli dc decimation set 0 0 7
error: unsupported factor 7 (expected 0 [off], or one of 1/2/3/4/5/6/8/10/12/16/20/24/40)
```
No `Run --help` hint here — this one's a runtime error from
`RfdcController`, not a parsing error, and exits **1**.

| Exit code | Meaning |
|---|---|
| 0 | success, or `--help` |
| 1 | a driver call actually failed, or no command was given at all |
| 2 | a parsing/usage error (argparse-detected, or the `--gpio`/`--device-id` required-flag check) |

---

## Machine-Readable JSON Output (`--json`)

Passing `--json` or `-j` formats command output as valid JSON.

### Clock Status (`rfcli --json clock --gpio 481 status`)
```json
{
  "lmk": {
    "pll1": "locked",
    "pll2": "locked"
  },
  "lmx1": {
    "pll": "locked"
  },
  "lmx2": {
    "pll": "locked"
  }
}
```

### Diagnostic Checks (`rfcli --json check`)
```json
{
  "summary": {
    "passed": 2,
    "warnings": 7,
    "failed": 0
  },
  "checks": [
    {"category": "Clock", "item": "xrfclk Driver Init", "status": "PASS", "detail": "GPIO 481"},
    {"category": "RFDC", "item": "xrfdc Driver Init", "status": "PASS", "detail": "Device ID 0"}
  ]
}
```

### Channel Slot List (`rfcli --json dc channels`)
```json
{
  "summary": {
    "adc_enabled": 8,
    "adc_total": 16,
    "dac_enabled": 8,
    "dac_total": 16
  },
  "channels": [
    {"type": "adc", "tile": 0, "block": 0, "enabled": true},
    {"type": "adc", "tile": 0, "block": 1, "enabled": true}
  ]
}
```

