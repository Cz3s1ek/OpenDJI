# Artosyn and ArtLynk

[Digital video](README.md) · [Display bridges](display-path.md)

**EXTERNAL** · The [Artosyn survey](https://github.com/LAP87/OpenDJI/blob/7c8c744/findings/digital-video/artosyn-artlynk.md)
compares [ar_libre](https://github.com/gehee/ar_libre) and
[FreeArtLynk](https://github.com/henkwiedig/FreeArtLynk).
It distinguishes AR8030 radio work, AR9201 systems and AR9311 ground hosts.
Product names alone do not identify the radio or host interface.

One reported AR8030 downlink profile used 20 MHz bandwidth, acquisition at
32 MS/s and processing at 22.4 MS/s. An FFT of 2048 gives 10.9375 kHz spacing.
The measurement covers one profile. Similar bandwidth on Sparrow2 leaves
synchronization, error correction, framing, host CPU budget and display timing
unverified. No native DJI headset receiver was demonstrated in this material.

For a display-only evaluation, start with decoded output from a ground receiver
and measure the additional capture and display latency independently.
