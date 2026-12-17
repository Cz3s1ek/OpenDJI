# HDZero receiver study

[Digital video](README.md) · [Receiver budget](../sdr/cpu-budget-and-fast-path.md)

**EXTERNAL / REPLAY** · The [14 December survey](https://github.com/LAP87/OpenDJI/blob/7c8c744/findings/digital-video/hdzero.md)
describes the [Tinkerglass alpha](https://github.com/0x796935/tinkerglass-mod-hdzero)
for G3 firmware 1600. Its host test used synthetic input. The reviewed material
leaves live transmitter lock, N3 support and diversity unverified.

The proposed narrowband route takes one 30.72 MS/s stream through a 20 MHz
capture filter, reduces it to 20.48 MS/s and packs I and Q into a single byte
per complex sample. This requires 20.48 MB/s of payload before overhead.
The reported 540p60 profile occupies roughly 14.74 MHz. Wideband replay
coverage does not demonstrate wideband capture.

Compare the [measured USB paths](../sdr/m7-usb-throughput.md) using the same
sample representation and buffer size. Measure sustained intake, decoder
completion, unique display updates and losses separately. The [N3 analog
bench](../sdr/n3-bench.md) illustrates why average throughput alone can hide
missed deadlines.
