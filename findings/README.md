# OpenDJI research

[Device guides](../README.md#quick-start) · [Discovery log](FINDINGS_LOG.md) · [Glossary](LEXICON.md) · [Function index](reversing/FUNCTION_INDEX.md)

| Device | Receiver | Start here |
|---|---|---|
| Goggles 2 · ZV900 | [Pigeon](sdr/pigeon-zv900-architecture.md) | [Analog bench](../docs/guides/g2-analog.md) |
| Goggles 3 · ZV902 | [Sparrow2](sdr/sparrow2-architecture.md) | [Receive cycle](sdr/analog-receive-cycle.md) |
| Goggles N3 · ZV300 | [Sparrow2](sdr/sparrow2-architecture.md) | [Decoder and antenna trials](sdr/n3-bench.md) |

## Research by question

| Topic | What you can find |
|---|---|
| [SDR and analog video](sdr/README.md) | Antennas, IQ capture, transport, diversity, CVBS, display and timing |
| [CEVA-X DSP](dsp/README.md) | Instruction tables, vector units, tooling and [N3 image verification](dsp/n3-live-verification.md) |
| [O4 research](o4/README.md) | Air Units, aircraft receiver profiles and recorded motion |
| [Digital video](digital-video/README.md) | HDZero, ArtLynk and external display paths |
| [O3 and O4 support](firmware/o3-compat-on-goggles.md) | Official compatibility across G2, G3 and N3 |
| [Firmware](firmware/README.md) | Build matrices, media and device observations |
| [Protocols and USB](protocol/README.md) | Controller communications and field hosts |
| [Display and mods](mods-and-ui/README.md) | Compositor, module lifecycle and comparisons |
| [Boot and recovery](root-and-security/README.md) | Device-specific observations and recovery research |
| [Reversing](reversing/README.md) | Cross-version symbol tables and analysis artifacts |

## Reading the evidence

Older reports use ✅ for hardware verification, ⚠️ for static, host or partial
evidence and ❌ for a result disproven under the stated conditions.

For new results record the model, build, date, method, source and limitations.
Label each claim **LIVE** for a physical measurement, **REPLAY** for recorded
or synthetic input, **STATIC** for code analysis, **EXTERNAL** for third-party
results or **HYPOTHESIS** for an untested idea. Mark **DISPROVEN** results
with the test conditions. Link **SUPERSEDED** results to their correction.
