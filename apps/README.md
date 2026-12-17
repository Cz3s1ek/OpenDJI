# ODJI applications

User-facing applications that consume the **ODJI sensor API** described in
[`../docs/reference/odji-sensor-api.md`](../docs/reference/odji-sensor-api.md).

The rule is simple: applications never open `usb0bulk10`, touch the Sparrow2
hook, or drive RXDFE/DMA directly.  The daemon owns the hardware and publishes
`analog.status`, `ant-survey.csv` and raw captures; apps read those files (or a
future socket stream).

## Current apps

| App | What it does |
|---|---|
| [`ant-heatmap/`](ant-heatmap/README.md) | Live per-chain RSSI, pair coherence and best-path view for N3/G3 |
| [`ant-compass/`](ant-compass/README.md) | Coarse RF direction finder from two-chain phase |
| [`rf-motion/`](rf-motion/README.md) | Passive motion score from signal/H-sync/scan changes |
| [`blackbox-viewer/`](blackbox-viewer/README.md) | Host-side ring of raw I/Q snapshots |

Shared helpers live in [`odji_app_common.py`](odji_app_common.py) (adb transport,
status/survey parsing, raw I/Q lane/pair statistics).

## Development

```sh
cd apps/ant-heatmap       && python3 -m unittest -v test_ant_heatmap.py
cd apps/ant-compass       && python3 -m unittest -v test_ant_compass.py
cd apps/rf-motion         && python3 -m unittest -v test_rf_motion.py
cd apps/blackbox-viewer   && python3 -m unittest -v test_blackbox_viewer.py
```

Apps are Python 3 stdlib only unless a specific app documents otherwise.
