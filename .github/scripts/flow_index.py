"""Re-anchor curated flow records against tracked source files and embed them offline."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import subprocess

INDEX = Path("docs/flow-index.json")
VIEW = Path("docs/flow-index.html")
GUIDE = Path("docs/README.md")
BLOB = re.compile(r'(<script type="application/json" id="data">).*?(</script>)', re.S)
ID = re.compile(r"Source fingerprint `[a-f0-9]{12}`")
DETAIL = ("module-", "g2-module-", "conf-", "status-")


def digest(content):
    return hashlib.sha256(content).hexdigest()


def relocate(lines, source):
    """Keep repeated excerpts at their exact line. Never guess a replacement."""
    old, text = source["line"], source["excerpt"]
    if not text.strip():
        raise ValueError(f"Empty excerpt in {source['file']}:{old}")
    if 1 <= old <= len(lines) and lines[old-1].strip().startswith(text):
        return old
    matches = [i for i, line in enumerate(lines, 1) if line.strip().startswith(text)]
    if len(matches) != 1:
        raise ValueError(f"Review {source['file']}:{old}, found {len(matches)} matches")
    return matches[0]


def verify_status(records, lines):
    daemon = "\n".join(lines["sdr/s2_sdr_daemon.c"])
    writer = daemon.split("static void write_analog_status(", 1)[1].split("\n}", 1)[0]
    menu = "\n".join(lines["mods/mods/analog-menu/analog_menu.c"])
    reader = menu.split("void am_status_parse(", 1)[1].split("\n}", 1)[0]
    keys = [set(re.findall(r'buf_str\(p, "([a-z0-9_]+)=', writer)),
            set(re.findall(r'am_get_(?:int|str)\(text, "([a-z0-9_]+)"', reader))]
    for role, actual in zip(("write", "read"), keys):
        indexed = {r["title"] for r in records
                   if r["id"].startswith("status-") and r["field"][role]}
        if actual != indexed:
            raise ValueError(f"Review analog.status {role} keys: {sorted(actual ^ indexed)}")


def render():
    data = json.loads(INDEX.read_text())
    records = data["records"]
    ids = {r["id"] for r in records}
    if len(ids) != len(records):
        raise ValueError("Duplicate record IDs")
    tracked = set(subprocess.check_output(["git", "ls-files", "-z"]).decode().split("\0"))
    lines, hashes = {}, {}
    english_levels = {"Code", "Configuration", "Host test", "Device test", "Documentation"}
    for record in records:
        if record["level"] not in english_levels:
            raise ValueError(f"Unknown English evidence label for {record['id']}")
        if not record["sources"] or set(record["related"]) - ids:
            raise ValueError(f"Missing evidence or unknown relation for {record['id']}")
        for source in record["sources"]:
            name = source["file"]
            if name not in lines:
                if name not in tracked or Path(name).is_symlink() or Path(name) in (INDEX, VIEW, GUIDE):
                    raise ValueError(f"Invalid source {name}")
                raw = Path(name).read_bytes()
                hashes[name] = digest(raw)
                lines[name] = raw.decode().splitlines()
            source["line"] = relocate(lines[name], source)
    verify_status(records, lines)
    data["flows"] = sum(not r["id"].startswith(DETAIL) for r in records)
    data["source_hashes"] = dict(sorted(hashes.items()))
    data["snapshot"] = digest(json.dumps(data["source_hashes"], sort_keys=True).encode())[:12]
    body = json.dumps(data, ensure_ascii=False, separators=(",", ":")).replace("<", "\\u003c")
    if '<html lang="en">' not in VIEW.read_text():
        raise ValueError("The public flow index must declare English as its language")
    html, count = BLOB.subn(lambda m: m[1]+body+m[2], VIEW.read_text())
    guide, labels = ID.subn(f"Source fingerprint `{data['snapshot']}`", GUIDE.read_text())
    if count != 1 or labels != 1:
        raise ValueError("Expected one embedded index and one source fingerprint")
    return {INDEX: body+"\n", VIEW: html, GUIDE: guide}


def check():
    try:
        for path, content in render().items():
            if path.read_text() != content:
                yield f"{path} stale, review sources and run python3 .github/scripts/flow_index.py --write"
    except (ValueError, KeyError, IndexError, OSError) as exc:
        yield f"Flow index: {exc}"


def build_pages(out):
    """Export the reviewed offline viewer with source links pinned to HEAD."""
    subprocess.run(["git", "diff", "--quiet", "HEAD", "--"], check=True)
    revision = subprocess.check_output(["git", "rev-parse", "HEAD"], text=True).strip()
    repo = "https://github.com/LAP87/OpenDJI"
    html = VIEW.read_text()
    replacements = {
        "if(location.pathname.endsWith('/docs/flow-index.html')){": "{",
        "a.href='../'+s.file+'#L'+s.line": (
            f"a.href='{repo}/blob/{revision}/'+s.file.split('/').map(encodeURIComponent).join('/')"
            "+(s.file.endsWith('.md')?'?plain=1':'')+'#L'+s.line"
        ),
        '<div class="brand">': f'<a class="brand" style="color:inherit;text-decoration:none" '
                              f'href="{repo}/tree/{revision}" aria-label="OpenDJI on GitHub">',
        'Flow index</small></div>': 'Flow index</small></a>',
    }
    for old, new in replacements.items():
        if html.count(old) != 1:
            raise ValueError(f"Review Pages template marker {old}")
        html = html.replace(old, new)
    out.mkdir(parents=True, exist_ok=False)
    (out / "index.html").write_text(html)
    (out / INDEX.name).write_bytes(INDEX.read_bytes())
    (out / ".nojekyll").touch()


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--write", action="store_true", help="refresh reviewed sources and HTML")
    mode.add_argument("--pages", type=Path, help="export a new GitHub Pages directory")
    args = parser.parse_args()
    if args.write:
        for path, content in render().items():
            path.write_text(content)
    errors = list(check())
    if errors:
        raise SystemExit("\n".join(errors))
    data = json.loads(INDEX.read_text())
    if args.pages:
        build_pages(args.pages)
    print(data["snapshot"], data["flows"], "flows,", len(data["records"]), "records,",
          len(data["source_hashes"]), "source files")
