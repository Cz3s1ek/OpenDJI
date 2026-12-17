# Comparing OcuSync receiver profiles

[O4 research](README.md) · [Profile data](data/o4-phy.csv)

**EXTERNAL** · The [OpenCode survey](https://github.com/LAP87/OpenDJI/blob/7c8c744/findings/o4/o4-link-phy.md)
summarized example captures from [OcuSync research](https://github.com/huangjiansheng321-cloud/dji-drone-ocusync-research).
These are receiver settings for individual recordings. No FPV Air Unit was
identified as a source of these three recordings.

| Aircraft | Label in survey | Processing rate | FFT | Bin spacing |
|---|---|---:|---:|---:|
| Air 2S | O3 | 30.72 MS/s | 2048 | 15 kHz |
| Air 3S | O4 | 30.72 MS/s | 1024 | 30 kHz |
| Mini 5 Pro | O4+ | 30.72 MS/s | 2048 | 15 kHz |

The processing rate divided by FFT length reproduces each spacing. For capture
duration use the original acquisition rate and count complex samples once,
including when I and Q occupy separate columns. The survey reports some
20 ms captures whose filenames suggest 200 ms.

For OpenDJI, record the actual capture duration and [sample layout](../sdr/rxdfe-and-iq-streaming.md)
before comparing transport rates. A recovered constellation alone says nothing
about playable video, sustained frame cadence or [Air Unit support](../firmware/o3-compat-on-goggles.md).
