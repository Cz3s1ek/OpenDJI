# O3 and O4 Air Unit compatibility

[Build matrices](README.md) · [O4 research](../o4/README.md) · [Digital video](../digital-video/README.md)

## Manufacturer support

| Goggles | Radio | O3 Air Unit | O4 Air Unit / Pro |
|---|---|---|---|
| G2 · ZV900 | Pigeon | Listed | Listed |
| G3 · ZV902 | Sparrow2 | Listed | Listed |
| N3 · ZV300 | Sparrow2 | Absent from DJI's list | Listed |

Sources checked 17 December 2026 against DJI's [O3 product specifications](https://www.dji.com/o3-air-unit)
and [O4 support table](https://www.dji.com/support/product/o4-air-unit).
The table concerns the named FPV Air Units. Aircraft carrying similar transmission
branding have their own pairing requirements. These are manufacturer listings,
with no new pairing tests by OpenDJI.

## Firmware evidence

DJI's [Goggles 3 release notes, page 3](https://dl.djicdn.com/downloads/DJI_Goggles_3/20241018/DJI_Goggles_3_Release_Notes_EN.pdf#page=3)
date G3 O3 support to **01.00.0300 on 25 July 2024**. The earlier
[compatibility survey](https://github.com/LAP87/OpenDJI/blob/7c8c744/findings/firmware/o3-compat-on-goggles.md)
inferred 01.00.0200 from cached release metadata. Prefer the dated DJI release note.

The survey found no O3 announcement in the ten N3 releases it examined.
A shared [Sparrow2 architecture](../sdr/sparrow2-architecture.md) cannot establish
that two builds support the same discovery, pairing, video or control modes.
The precise limitation on N3 remains unresolved. Neither an N3 hardware
incompatibility nor a software-only solution has been demonstrated.

For a new observation, record the exact headset and Air Unit builds, product
selection, pairing outcome, sustained live image and recording result separately.
Compare against the [N3 firmware matrix](zv300-firmware-matrix.md).
