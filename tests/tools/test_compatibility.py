"""docs/compatibility.json names the same games and programs as games/*/config.toml."""
import json
import pathlib
import re
import sys

root = pathlib.Path(sys.argv[1])
listed = {g["id"]: g["program_sha256"] for g in json.loads((root / "docs/compatibility.json").read_text(encoding="utf-8"))["games"]}
made_for = {}
for config in (root / "games").glob("*/config.toml"):
    made_for[config.parent.name] = re.search(r'^program = "([0-9a-f]{64})"$', config.read_text(encoding="utf-8"), re.M).group(1)
assert listed == made_for, (listed, made_for)
print("compatibility.json matches", len(listed), "games")
