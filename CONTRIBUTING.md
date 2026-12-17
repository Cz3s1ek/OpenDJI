# Contributing

Codex and OpenCode share the [repository agent guide](AGENTS.md).

Use English for public documentation, interface text, search terms and flow summaries. Preserve original source excerpts and technical identifiers.

OpenDJI is MIT-licensed and owner-controlled. Small, focused pull requests are welcome.

## What we accept

- Original code, original findings and original tooling.
- Material derived from **public** protocol documentation, public specifications, or
  interfaces you documented yourself by black-box observation of your own hardware.
- Bug reports and test cases that reproduce a problem on a supported build.

## What we do not accept

- Code, strings, assets or documentation taken from a closed-source or proprietary
  product, whether decompiled, extracted, scraped or copied by hand.
- Redistributed vendor binaries, installers, blobs or firmware images.
- Anything gated behind an account, a paid plugin licence or a per-device lock.
- Changes that add references to commercial third-party products by name.

If a contribution mixes original work with material of that kind, the whole pull request
is closed rather than partially merged — we cannot verify the boundary of a fragment.

## How to submit

1. Fork, branch from the current `main`, and keep the change scoped to one concern.
2. Rebase on `main` before opening the pull request; `main` requires a linear history and
   branches that are up to date, so a stale branch cannot be merged.
3. Run the suites locally:

   ```sh
   python3 -m unittest discover -s mods/tests -p 'test_odji_ctl.py'
   for app in ant-heatmap ant-compass rf-motion blackbox-viewer; do
       python3 -m unittest discover -s "apps/$app" -p 'test_*.py'
   done
   cd sdr && gcc -O2 -Wall analog_routes.c test_analog_routes.c -o /tmp/t && /tmp/t
   cd sdr && gcc -O2 -Wall test_video_state.c -o /tmp/tv && /tmp/tv
   ```

   CI runs the same commands; a required `test` check must be green.
4. Describe what you measured or changed, and on which hardware and firmware build.
   "It works for me" is not a test result; name the device, the build and what you ran.

## Scope and tone

Findings state what was observed, on which unit, with which method — and stay scoped to
that. Negative results are reported as "not observed on this build", not as general claims.
Documentation is written as reference material: no session logs, no narrative, no
commentary about how material was obtained.

## Repository hygiene

Before opening a pull request, make sure it contains no:
- device serial numbers, ADB IDs, personal MACs, private LAN IPs, or personal paths/usernames;
- raw DJI flight logs (`flight_record/`, `*.DAT`, `DJIFlightRecord*`);
- extracted DJI vendor binaries (`*.img`, `bootarea*`, firmware archives).


## Documentation checks

Start with the [guides](docs/README.md) for user instructions or the
[research index](findings/README.md) for evidence and status labels.
Add new findings to their topic index. Link superseded work through the
[archive register](archive/README.md). Keep moved pages discoverable using a
short pointer following the [mobile host example](findings/mobile-otg-aoa.md).

Stage new files so the offline check can see them, then run
`python3 .github/scripts/check_docs.py` from the repository root.
It checks relative Markdown links and headings, catalog coverage, reachability,
known retired paths and the [flow index](docs/README.md#flow-index) against its tracked sources.
It does not contact devices or check external websites.

For documentation-only branches, run
`python3 .github/scripts/check_docs.py --docs-only-base origin/main`
after committing. CI applies this additional comparison to pull requests
from `docs/*`, `codex/unified-cleanup` and those labelled `documentation-only`.
The guard allows Markdown, the documentation scripts and workflow, the
`docs/reference/` ignore exception, specific byte-identical evidence moves,
the O4 profile CSV, flow JSON, the reviewed English template migration, embedded data updates and Python edits with unchanged syntax trees
after removing module docstrings. The one-time English translations in
`sdr/`, `tools/controllers/` and `tools/rescue/assets/` are limited to the
exact original and translated Git blobs listed in `check_docs.py`.
