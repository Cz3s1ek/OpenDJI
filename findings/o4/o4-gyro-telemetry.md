# O4 recording and gyro metadata

[O4 research](README.md) · [DVR design](../sdr/analog-dvr-design.md)

**EXTERNAL** · The [gyro survey](https://github.com/LAP87/OpenDJI/blob/7c8c744/findings/o4/o4-gyro-telemetry.md)
compares projects including [o4fix](https://github.com/vadimbryl/o4fix) and
[DJIFix](https://github.com/parhipov/DJIFix). Some recordings showed abrupt
orientation changes without corresponding motion. A proposed relation to
sensor initialization remains a hypothesis. The reports cannot establish a
defect across production batches.

In the samples described, the MP4 `djmd` track contained fused orientation
quaternions ordered `[w,x,y,z]`, with duplicated values and about 1,000 unique
samples per second. Inspect timestamps, stabilization settings and track
presence before assuming that layout on another build.

To distinguish a recording artifact from a headset issue, compare original
video frames, metadata timestamps and a separately timed motion log. Check
the headset recording independently. A duplicated attitude value alone cannot
identify a missed video field. Keep the original file for comparison.
