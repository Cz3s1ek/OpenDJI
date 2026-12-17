# Device guides and reference

Start with the [model selector](../README.md) or go to [research by device](../findings/README.md).

## Guides

- [Goggles 2 analog bench](guides/g2-analog.md) covers the Pigeon receiver and preview.
- [Goggles 3 and N3 quick start](../README.md#quick-start) covers the Sparrow2 stack.
- [Controllers over USB](guides/rc-and-motion-usb.md) lists expected devices and observations.
- [Windows field notes](guides/windows-field-notes.md) cover drivers and USB capture.

## Application development

Use the [sensor API](reference/odji-sensor-api.md) with the [example apps](../apps/README.md).
The [mod catalog](../mods/README.md#mod-catalog) covers on-device components.

## Flow index

[Open the interactive site](https://lap87.github.io/OpenDJI/) · [Offline HTML](flow-index.html) · [JSON records](flow-index.json) · [Receiver map](../findings/sdr/README.md)

Open the HTML locally in a browser to search the index by menu action,
model, firmware or status key. Expand a source to inspect its excerpt and line.
Source fingerprint `15a0f611b553` identifies the sorted source paths and SHA-256
hashes. It is independent of the Git commit ID.

The JSON contains the curated descriptions, relations and source excerpts.
After reviewing changes, update affected descriptions and excerpts, then run
`python3 .github/scripts/flow_index.py --write` from the repository root.
This refreshes exact line matches, counts, hashes, the fingerprint and the
embedded copy. Changed or ambiguous excerpts require manual review.
Run without `--write` to validate without changing files.


### GitHub Pages

The published page links to the source revision used for the build.
Publication is a separate step from editing the hybrid branch. From a clean,
pushed revision, run `python3 .github/scripts/flow_index.py --pages /tmp/opendji-site`
with a new output directory. Review the rendered page, then publish only
`index.html`, `flow-index.json` and `.nojekyll` at the root of `gh-pages`.
The site embeds its data and loads without an API connection. Source links
open GitHub. For a local checkout, the original HTML uses relative paths.
