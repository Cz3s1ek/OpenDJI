# OpenDJI agent guide

## Branches and worktrees

- Give each active development thread its own branch and Git worktree.
  Name branches by task and topic. Use `feat/`, `fix/`, `research/`, `docs/`,
  `perf/`, `test/`, `cleanup/`, `backup/` or `integration/`. Omit agent names.
- Check `git worktree list` and `git branch --all` before creating a checkout.
  Use `git worktree add -b <branch> <path> <base>` with the agreed base.
  Reuse your assigned worktree. Preserve concurrent changes and never force
  a branch into another checkout.
- Verify the repository root, branch and `git status` before editing. Work
  only in your assigned checkout. Coordinate shared files and hardware
  access separately.

## 1. Scope

Work on owner-controlled hardware. Keep RF work receive-only. The mod manager
must never flash firmware or write to boot images, partitions or `/system`.

### 1.1 Module boundaries

Respect the [mod manager's](mods/host/README-manager.md) write limits and kill
switch. A probe of `/vendor/odji/` does not establish general write access.

### 1.2 Evidence

Record the device, firmware, date, method, source and limitations. Use the
[evidence labels](findings/README.md#reading-the-evidence). Scope negative
results to the tested conditions. Distinguish external reports from local
measurements. Preserve raw evidence, technical identifiers and attribution.

## 2. Where changes belong

- Write documentation, comments, UI text and commit messages in English.
  Use neutral language and cite sources for specific claims.
- Put instructions in [guides](docs/README.md) and research in
  `findings/<topic>/`. Link each finding from its topic README.
- Summarize discoveries in dated files under `findings/log/`. Keep
  [FINDINGS_LOG.md](findings/FINDINGS_LOG.md) as the index.
- Register superseded work in the [archive](archive/README.md) and link
  it to the current finding.

## 3. Verify changes

If indexed sources change, review the [flow records](docs/README.md#flow-index)
and excerpts in `docs/flow-index.json`, then run
`python3 .github/scripts/flow_index.py --write`.

Stage new pages before running `python3 .github/scripts/check_docs.py` from
the repository root. Run the relevant [tests](CONTRIBUTING.md#how-to-submit)
and report what you verified and what remains untested.
