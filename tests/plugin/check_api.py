"""Every runtime function the recompiler writes into a game's code must be
reachable from a plugin: in plugin_api.h's table, or inline in the headers.
A game built into the program links without it, so only players would notice.

Usage: check_api.py SOURCE_DIR
"""
import pathlib
import re
import sys

root = pathlib.Path(sys.argv[1])
written = set()
for name in ("emit.cpp", "recompile.cpp"):
    written |= set(re.findall(r"\b((?:rt|mem)_[a-z0-9_]+)\(", (root / "tools/recomp" / name).read_text()))
table = set(re.findall(r"^\s+[RV]\((?:\w+, )?(\w+), \(", (root / "src/plugin/plugin_api.h").read_text(), re.M))
headers = "".join((root / "src/runtime" / name).read_text() for name in ("psx_runtime.h", "psx_cpu_ops.h"))
inline = set(re.findall(r"^static inline [\w ]+?\*? ?(\w+)\(", headers, re.M)) | set(re.findall(r"^#define (\w+)\(", headers, re.M))
missing = sorted(written - table - inline)
if len(written) < 20 or not table or not inline:
    sys.exit(f"found only {len(written)} calls, {len(table)} in the table and {len(inline)} inline: this check needs an update")
if missing:
    sys.exit("not in src/plugin/plugin_api.h: " + ", ".join(missing))
print(f"{len(written)} calls, all reachable from a plugin")
