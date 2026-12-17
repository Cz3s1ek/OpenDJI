# Does sync survive a damaged picture?

Run the offline PAL/NTSC experiment from the repository root:

```sh
gcc -O3 -Wall -Wextra -DODJI_FM_CVBS_TEST sdr/fm_cvbs_demod.c \
    sdr/test_fm_cvbs.c -lm -o "$HOME/test-rx-transients"
"$HOME/test-rx-transients" --transients
```

[CSV](rx-transients.csv) records all 40 synthetic cases. The test models
overload duration, not radio register latency. No runtime change.

| +30 dB duration | NTSC affected rows | PAL affected rows | H-sync count change |
|---|---:|---:|---:|
| 200 µs | 3 | 3 | 0 |
| 2 ms | 32 | 31 | 0 |
| 10 ms | 156 | 154 | 0 |

An affected row has mean absolute luma error above 8 codes over columns
20–619 versus the clean decode of the same IQ. This is not a missing-row
count. The H-sync column compares total accepted edges across three fields;
equal totals do not prove continuous lock. PSNR compares the decoded image
to the source chart using the usual inner crop.

## Method and controls

At 15.36 MSPS and 30 dB synthetic SNR, multiply both IQ components (including
noise) by 31.62 for the specified interval starting about 4 ms into the last
field. Clamp each component to a model signed 12-bit ADC. Count a complex
sample once if either component reaches a rail. This models hard clipping,
not front-end compression or the response of a particular AGC.

Normalizing each clipped vector to a constant magnitude cannot recover its
original angle. It gave the same affected-row counts as the single lane.
For the diversity experiment the second lane is a synchronized, quarter-turn
rotated copy with 1/16 amplitude. Calculate phase differences separately,
then select the less clipped active lane per 256 samples (16.67 µs).
This avoids a synthetic phase discontinuity at a lane switch. The selector
has no knowledge of when the injected transient occurs.

With this **ideal** backup the affected-row count fell to zero. With a
silent backup or both lanes saturated, it stayed at the single-lane result.
The backup shares the same noise and delay; a real weak antenna may have
poor SNR, interference or skew. Replay synchronized recordings before
using this selector in a live path. A real comparison should also record
clipped fractions per lane, lost samples, time to first intact field and
row age on a moving chart.

## External reference

[Tinkerglass PR 125](https://github.com/tinkerglass-org/tinkerglass/pull/125)
at `4038b726` reports clipping ending after 2 ms in two power-on trials,
versus 51 and 202 ms on main. These are the author's separate bench trials,
not results of this simulation. That PR reports four receivers at 20 MHz;
the two-lane limit of OpenDJI's current capture format should not be
generalized to the whole G3. No Tinkerglass source is included here.
