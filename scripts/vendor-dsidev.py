#!/usr/bin/env python3
"""Vendor only committed DSiDev library/loader sources. Never copy local credentials."""
import argparse
from pathlib import Path
import subprocess

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("source", type=Path)
parser.add_argument("--revision", default="HEAD")
args = parser.parse_args()
repository = Path(__file__).resolve().parents[1]
revision = subprocess.check_output(["git", "-C", str(args.source), "rev-parse", args.revision], text=True).strip()
files = subprocess.check_output(["git", "-C", str(args.source), "ls-tree", "-r", "--name-only", revision, "--", "devkit"], text=True).splitlines()
target = repository / "third_party/dsidev"
selected = [path for path in files if path.startswith(("devkit/include/", "devkit/src/", "devkit/third_party/"))
            or path in ("devkit/LICENSE", "devkit/build-loader.sh")]
for path in selected:
    relative = Path(path).relative_to("devkit")
    destination = target / relative
    destination.parent.mkdir(parents=True, exist_ok=True)
    destination.write_bytes(subprocess.check_output(["git", "-C", str(args.source), "show", f"{revision}:{path}"]))
    if destination.suffix == ".sh":
        destination.chmod(0o755)
(target / "ORIGIN.txt").write_text(f"https://github.com/AdetsGithub/nds-shell\n{revision}\ndevkit/\n"
    "The C agent is MIT; the ROM loader is GPL-2.0-or-later. See included notices.\n")
print(f"Vendored DSiDev from {revision}")
