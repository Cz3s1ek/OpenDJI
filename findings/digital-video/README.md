# Digital video on DJI goggles

[Research index](../README.md) · [Display research](../mods-and-ui/README.md)

Separate reception of a radio waveform, reconstruction of pictures and
presentation on the panel. Each needs its own evidence.

| System | Where pictures come from | Evidence available here |
|---|---|---|
| [DJI O3 and O4](../firmware/o3-compat-on-goggles.md) | Stock headset and Air Unit pair | Manufacturer support by model |
| [HDZero](hdzero.md) | Proposed G3 Sparrow2 receiver | External alpha with synthetic input |
| [ArtLynk](artosyn-artlynk.md) | External ground receiver or experimental host decoder | One reported AR8030 profile |
| [Display bridges](display-path.md) | Host or external receiver supplies video | Model-specific paths and latency boundaries |
| [Analog comparison](../sdr/README.md) | Pigeon on G2, Sparrow2 on G3 and N3 | OpenDJI measurements by build |

The [December survey](https://github.com/LAP87/OpenDJI/tree/7c8c744/findings/digital-video)
provides the third-party reports summarized here. No new digital receiver
implementation or hardware validation accompanies these notes.
