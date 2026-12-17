# ant-heatmap

A terminal heatmap for every Sparrow2 RXDFE chain and every capturable
two-chain pair.  Works on **N3** (2 chains) and **G3** (4 chains), live over
`adb` or from saved files.

It is a pure consumer of [`../../docs/reference/odji-sensor-api.md`](../../docs/reference/odji-sensor-api.md):
`analog.status` for live state and `ant-survey.csv` for per-chain/per-pair
measurements.  It never touches USB, the hook or RXDFE registers.

Live-verified on N3 (2 chains) and G3 (4 chains + all 6 pairs); see
[`../../findings/sdr/ant-heatmap-g3.txt`](../../findings/sdr/ant-heatmap-g3.txt)
and [`../../findings/sdr/antenna-paths-and-combos.md`](../../findings/sdr/antenna-paths-and-combos.md).

## Run

```sh
# Live from the goggles (daemon must be running)
./ant_heatmap.py

# One snapshot, no colour
./ant_heatmap.py --once --no-color

# JSON for another tool
./ant_heatmap.py --once --json

# Replay saved files (offline / tests)
./ant_heatmap.py --status-file fixtures/status-g3.txt \
                 --survey-file fixtures/survey-g3.csv --once --no-color
```

Useful options:

| Option | Meaning |
|---|---|
| `--serial SERIAL` | select a specific adb device |
| `--interval 1.0` | status poll interval |
| `--survey-every 10` | run `ant-survey` every N seconds (`0` disables) |
| `--trigger-survey` | run one survey before the first render |
| `--width 14` | bar width |
| `--json` | one JSON report and exit |

The daemon must be up and in analog mode, e.g.:

```sh
./sdr/odji_analog_start.sh
./sdr/analog_ctl.sh mode analog 5805
./sdr/analog_ctl.sh survey 5
```

## Output

N3 example (only `ANT2`/`ANT3` are real; `RX0`/`RX1` are shown as G3 slots):

```text
ODJI antenna heatmap   target=n3  route=host16
mode=div  role=div  mask=0x000c  signal=-67 dBm  hsync=100  cvbs=1  frames=205

CHAINS  (single-chain RMS x10)
  RX0   0x0001  ..............  n/a (G3)
  RX1   0x0002  ..............  n/a (G3)
  ANT2  0x0004  ..............     29
  ANT3  0x0008  ##############   1914

PAIRS  (2-chain capture, last survey)
  MASK   CHAINS        RMS0  RMS1   CORR SIGN  VERDICT
  0x000c ANT2+ANT3      653   651   +449    +  partial, strong

BEST  chain=0x0008 ANT3 (1914)   pair=0x000c ANT2+ANT3 (corr +449)
```

G3 adds `RX0`/`RX1` and the mixed pairs `0x03`/`0x05`/`0x06`/`0x09`/`0x0a`.

## What the numbers mean

- **RMS x10**: DC-removed RMS from the daemon's last-quarter window, retried
  three times to survive the stock RF duty cycle.  `CHAINS` uses the last
  survey single when present, otherwise the AUTO `ant_scan` values.
- **CORR**: normalized cross-lane correlation ×1000 (−1000..+1000).
- **SIGN**: `+` in-phase, `-` anti-phase.  `COMBINE` uses this sign.
- **VERDICT**: `coherent, strong`, `coherent`, `anti-phase`, `partial`,
  `noise`, or `no data`.

## Tests

```sh
python3 -m unittest -v test_ant_heatmap.py
```

14 host tests cover parsing, N3/G3 model selection, verdicts, rendering, JSON
and the CLI.  No device is required.
