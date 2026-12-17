# O4 research

[All findings](../README.md) · [Goggle compatibility](../firmware/o3-compat-on-goggles.md)

| Question | Evidence | Scope |
|---|---|---|
| Which goggles list the Air Units? | [O3 and O4 matrix](../firmware/o3-compat-on-goggles.md) | Manufacturer documentation |
| What did third-party receivers observe? | [Video-link measurements](o4-link-phy.md) · [CSV](data/o4-phy.csv) | Aircraft IQ recordings |
| Why might recorded motion jump? | [Gyro metadata](o4-gyro-telemetry.md) | External reports about air-side MP4 files |
| Can other video reach the display? | [Digital video paths](../digital-video/README.md) | Receiver and display evidence by model |

Keep the aircraft, FPV Air Unit and headset firmware identities separate.
The [SDR Transmission 2 case study](https://github.com/LAP87/OpenDJI/blob/7c8c744/findings/o4/sdr-transmission-2.md)
concerns a separate camera link. Its observations provide no O4 Air Unit
compatibility result. Likewise, DroneID observations concern a different
broadcast from the video link.

The [original survey](https://github.com/LAP87/OpenDJI/tree/7c8c744/findings/o4)
is the provenance for these external observations. No new RF tests were performed.
