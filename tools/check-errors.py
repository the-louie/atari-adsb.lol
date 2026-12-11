#!/usr/bin/env python3
"""docs/errors.md against the sources: every "ERR: xx" code used in
atari-prg/src, esp32-fw/src and utils/sim has a row, ids are unique, and
(with --all) every row is used somewhere.

    tools/check-errors.py [--all]
"""
import re
import sys
from pathlib import Path

root = Path(__file__).resolve().parents[1]
rows = re.findall(r"^\| ([0-9A-F]{2}) \| ([^|]+) \|", (root / "docs/errors.md").read_text(), re.M)
ids = [i for i, _ in rows]
errors = [f"id {i} has two rows" for i in sorted(set(ids)) if ids.count(i) > 1]

used: dict[str, list[str]] = {}
sources = [*root.glob("atari-prg/src/*.[chS]"), *root.glob("esp32-fw/src/*.[ch]*"),
           *(p for p in root.glob("utils/sim/*.py") if not p.name.startswith("test_"))]
for path in sources:
    for code in re.findall(r"ERR: ([0-9A-Fa-f]{2})\b", path.read_text(encoding="utf-8")):
        used.setdefault(code, []).append(path.relative_to(root).as_posix())
for code, where in sorted(used.items()):
    if code not in ids:
        errors.append(f"ERR: {code} in {', '.join(sorted(set(where)))} has no row in docs/errors.md")
if "--all" in sys.argv:
    errors += [f"row {i} ({n.strip()}) is used nowhere" for i, n in rows if i not in used]
for e in errors:
    print(f"check-errors: {e}", file=sys.stderr)
sys.exit(1 if errors else 0)
