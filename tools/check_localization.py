"""Check that every language Mod Settings ships has exactly the English keys.

For each src/wolvenkit/source/raw/mod_settings/localization/<lang>.json.json other than en-us:
  - the same keys as en-us, none missing and none extra;
  - no empty text;
  - the same {placeholders} in each text as the English one.
Every raw language must be listed in src/archiveXL/ModSettings.archive.xl and every listed one must have a raw file.

  python tools/check_localization.py     # exit 1 on any problem
  python tools/check_localization.py --missing de-de   # print the English entries a language lacks, as json
  ... --merge de-de de.json   # write a {key: text} json into de-de's raw file, in English key order

A change to an English text needs the other languages changed too: the check sees only keys, not meaning.
"""

import argparse
import json
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
LOCALIZATION = ROOT / "src" / "wolvenkit" / "source" / "raw" / "mod_settings" / "localization"
CONFIG = ROOT / "src" / "archiveXL" / "ModSettings.archive.xl"
PLACEHOLDER = re.compile(r"\{[A-Za-z_]+\}")


def entries(path: Path) -> dict[str, str]:
    data = json.loads(path.read_text(encoding="utf-8"))
    return {e["secondaryKey"]: e.get("femaleVariant", "") for e in data["Data"]["RootChunk"]["root"]["Data"]["entries"]}


def merge(lang: str, texts: Path) -> None:
    """Write {key: text} into lang's raw file: the English file with each text replaced, keeping what lang already
    has for keys texts lacks."""
    english_path = LOCALIZATION / "en-us.json.json"
    data = json.loads(english_path.read_text(encoding="utf-8"))
    target = LOCALIZATION / f"{lang}.json.json"
    old = entries(target) if target.exists() else {}
    new = json.loads(texts.read_text(encoding="utf-8"))
    for entry in data["Data"]["RootChunk"]["root"]["Data"]["entries"]:
        key = entry["secondaryKey"]
        entry["femaleVariant"] = new.get(key, old.get(key, entry["femaleVariant"]))
        if entry.get("maleVariant"):
            entry["maleVariant"] = entry["femaleVariant"]
    target.write_text(json.dumps(data, indent=2, ensure_ascii=False) + "\n", encoding="utf-8", newline="\n")
    print(f"wrote {target.relative_to(ROOT)}")


def listed_languages() -> set[str]:
    return set(re.findall(r"^\s+([a-z]{2}-[a-z]{2}):", CONFIG.read_text(encoding="utf-8"), re.M))


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--missing", metavar="LANG", help="print the English entries LANG lacks and exit")
    parser.add_argument("--merge", nargs=2, metavar=("LANG", "JSON"), help="write a {key: text} json into LANG's raw file")
    args = parser.parse_args()
    if args.merge:
        merge(args.merge[0], Path(args.merge[1]))
        return 0

    english = entries(LOCALIZATION / "en-us.json.json")
    files = {p.name.removesuffix(".json.json"): p for p in LOCALIZATION.glob("*.json.json")}
    if args.missing:
        have = entries(files[args.missing]) if args.missing in files else {}
        print(json.dumps({k: v for k, v in english.items() if k not in have}, indent=2, ensure_ascii=False))
        return 0

    problems = []
    listed = listed_languages()
    for lang in sorted(set(files) - listed):
        problems.append(f"{lang}: has a raw file but is not listed in {CONFIG.name}")
    for lang in sorted(listed - set(files)):
        problems.append(f"{lang}: listed in {CONFIG.name} but has no raw file")
    for lang, path in sorted(files.items()):
        if lang == "en-us":
            continue
        text = entries(path)
        for key in sorted(set(english) - set(text)):
            problems.append(f"{lang}: missing {key}")
        for key in sorted(set(text) - set(english)):
            problems.append(f"{lang}: extra {key} (not in en-us)")
        for key in sorted(set(text) & set(english)):
            if not text[key].strip():
                problems.append(f"{lang}: {key} is empty")
            elif sorted(PLACEHOLDER.findall(text[key])) != sorted(PLACEHOLDER.findall(english[key])):
                problems.append(f"{lang}: {key} placeholders {PLACEHOLDER.findall(text[key])}, English has {PLACEHOLDER.findall(english[key])}")
    for p in problems:
        print(p)
    print(f"{len(files)} languages, {len(english)} keys: {'ok' if not problems else f'{len(problems)} problems'}")
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
