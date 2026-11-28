"""Rebuild src/wolvenkit/packed/archive/pc/mod/ModSettings.archive with the WolvenKit CLI.

Steps:
  1. Deserialize each localization json in src/wolvenkit/source/raw/mod_settings/localization/
     (`<lang>.json.json`) whose content differs from its src/wolvenkit/source/archive/ file.
  2. Pack src/wolvenkit/source/archive/ into ModSettings.archive.
  3. Unbundle the new archive and check it holds exactly the files in source/archive/.

Only localization is edited as text; the widget is edited in the Wolvenkit GUI and saved into source/archive/.
The packed archive is committed (CMake only copies it), so commit it after running this.

  python tools/pack_archive.py           # import + pack + verify
  python tools/pack_archive.py --check   # only report raw json that differs from source/archive, exit 1 if any

The CLI is --cli, else WOLVENKIT_CLI (WolvenKit.Console 9.0.1, the GitHub release zip).
"""

import argparse
import filecmp
import json
import os
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
WK = ROOT / "src" / "wolvenkit"
RAW = WK / "source" / "raw"
LOCALIZATION = RAW / "mod_settings" / "localization"
SOURCE = WK / "source" / "archive"
OUTPUT = WK / "packed" / "archive" / "pc" / "mod" / "ModSettings.archive"


def run(cli: Path, *args: str) -> None:
    # The CLI exits 0 with no output on some bad invocations, so callers verify results.
    result = subprocess.run([str(cli), *args, "-v", "Minimal"], capture_output=True, text=True)
    if result.returncode != 0 or "Error" in result.stdout:
        sys.exit(f"WolvenKit.CLI {' '.join(args)} failed ({result.returncode}):\n{result.stdout}{result.stderr}")


def serialize(cli: Path, cr2w: Path, out: Path) -> object:
    out.mkdir(parents=True)
    run(cli, "cr2w", "-s", str(cr2w), "-o", str(out))
    return json.loads(next(out.glob("*.json")).read_text(encoding="utf-8"))["Data"]["RootChunk"]


def stale_files(cli: Path, tmp: Path) -> list[tuple[Path, Path]]:
    """(built CR2W, target) for raw jsons whose content differs from source/archive, compared after a full
    round trip (serializing adds default fields a hand-written raw json may omit)."""
    stale = []
    for raw in sorted(LOCALIZATION.glob("*.json.json")):
        target = SOURCE / raw.relative_to(RAW).with_suffix("")
        out = tmp / "import" / raw.name
        out.mkdir(parents=True)
        run(cli, "cr2w", "-d", str(raw), "-o", str(out))
        built = out / raw.with_suffix("").name
        if not built.exists():
            sys.exit(f"cr2w -d produced nothing for {raw}")
        if not target.exists() or serialize(cli, built, tmp / "new" / raw.name) != serialize(cli, target, tmp / "old" / raw.name):
            stale.append((built, target))
    return stale


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--check", action="store_true", help="report stale raw json and exit 1 if any")
    parser.add_argument("--cli", default=os.environ.get("WOLVENKIT_CLI"), help="WolvenKit.CLI.exe (default: WOLVENKIT_CLI)")
    args = parser.parse_args()
    if not args.cli:
        sys.exit("give --cli or set WOLVENKIT_CLI to WolvenKit.CLI.exe (WolvenKit.Console 9.0.1)")
    cli = Path(args.cli)

    with tempfile.TemporaryDirectory() as tmp_str:
        tmp = Path(tmp_str)
        stale = stale_files(cli, tmp)
        for _, target in stale:
            print(f"stale: {target.relative_to(ROOT)}")
        if args.check:
            sys.exit(1 if stale else 0)
        for built, target in stale:
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(built, target)
            print(f"imported: {target.relative_to(ROOT)}")

        pack_out = tmp / "pack"  # pack names the archive after the input folder
        run(cli, "pack", str(SOURCE), "-o", str(pack_out))
        archive = pack_out / "archive.archive"
        unpacked = tmp / "verify"
        run(cli, "unbundle", str(archive), "-o", str(unpacked))
        want = sorted(p.relative_to(SOURCE) for p in SOURCE.rglob("*") if p.is_file())
        got = sorted(p.relative_to(unpacked) for p in unpacked.rglob("*") if p.is_file())
        if want != got:
            sys.exit(f"archive file list mismatch:\n  missing {set(want) - set(got)}\n  extra {set(got) - set(want)}")
        bad = [p for p in want if not filecmp.cmp(SOURCE / p, unpacked / p, shallow=False)]
        if bad:
            sys.exit(f"archive content mismatch: {bad}")
        OUTPUT.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(archive, OUTPUT)
        print(f"packed {len(want)} files -> {OUTPUT.relative_to(ROOT)} ({OUTPUT.stat().st_size} bytes)")


if __name__ == "__main__":
    main()
