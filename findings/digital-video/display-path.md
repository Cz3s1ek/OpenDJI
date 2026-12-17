# Getting decoded video onto a headset

[Digital video](README.md) · [Compositor](../mods-and-ui/display-compositor-and-ui.md)

**EXTERNAL** · These timings come from the [display survey](https://github.com/LAP87/OpenDJI/blob/7c8c744/findings/digital-video/display-path.md).
Different measurement endpoints prevent direct ranking.

| Headset and route | Reported time | Measurement boundary |
|---|---:|---|
| G2 / Integra Virtual Flight bridge | ~10–12 ms | Monitor to lens, host OS dependent |
| G3 PC display with KMS and NVENC | ~13–14 ms | Host capture to displayed image |
| G3 output to QuestVisor | ~23 ms | PC arrival to Quest display, reverse direction |

For N3 see the local [PC display module](../../mods/mods/pc-display/README.md).
For G2 see the [VIDEO0 presenter](../../mods/mods/g2-video0/README.md).
Neither source establishes the above external timings on a different headset.

For an external receiver include RF decoding, HDMI capture, encoding, transport,
queueing and presentation. Record the input cadence, distinct displayed frames,
median and tail latency, and dropped frames over the same interval. A nominal
60 Hz panel refresh allows about 16.67 ms between refreshes. Pipeline latency
can exceed that interval even while throughput stays at 60 frames/s.
