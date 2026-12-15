#!/usr/bin/env python3
"""
Copyright (c) 2026-2027 The OSCAR Team

Bring the OSCAR Team's copyright notices up to a given year.

    python Tools/update_copyright_year.py 2027            dry run: report only, change nothing
    python Tools/update_copyright_year.py 2027 --list     dry run, naming every file
    python Tools/update_copyright_year.py 2027 --apply    change the files

Rules:
    2019-2026  ->  2019-2027     a range gets a new end year
    2026       ->  2026-2027     a single year becomes a range
    2027       ->  unchanged     and so is anything that already reaches the year

Only notices with a copyright sign, a year and "OSCAR Team" (any capitalization, "The" optional)
are changed. Other holders' notices are never touched. Only files tracked by git are read.
Notices that are deliberately left alone are listed with the reason, and so are lines that look
like a notice but that the pattern does not recognize, so that nothing is missed silently.

Files are handled as bytes, so line endings and text encodings stay as they are.
"""

import argparse
import re
import subprocess
import sys
from collections import Counter
from pathlib import Path

# (c), &copy;, &amp;copy; or the copyright sign in UTF-8 or Latin-1
SIGN = rb"(?:\([cC]\)|&(?:amp;)?copy;|\xc2\xa9|\xa9)"

NOTICE = re.compile(
    rb"(?P<head>" + SIGN + rb"[ \t]*)"
    rb"(?P<first>\d{4})(?:[ \t]*-[ \t]*(?P<last>\d{4}))?"
    rb"(?P<tail>,?[ \t]+(?:by[ \t]+)?(?:the[ \t]+)?oscar team)",
    re.IGNORECASE)

# Looks like a notice: used to report what NOTICE fails to recognize
SUSPECT = re.compile(rb"(?:" + SIGN + rb"|copyright).*\d{4}.*oscar team", re.IGNORECASE)

# Paths that are left alone, with the reason. The first match wins.
SKIP = [
    (re.compile(r"(^|/)thirdparty/"), "third-party code"),
    (re.compile(r"^Translations/"), "translations: lupdate takes the text from the source code"),
    (re.compile(r"^Notes/"), "dated notes and plans"),
    (re.compile(r"(^|/)release_notes"), "release notes: edited by hand"),
    (re.compile(r"(^|/)credits"), "credits: edited by hand"),
    (re.compile(r"\.xxxx$"), "old page templates"),
    (re.compile(r"^Htmldocs/about-"), "translated About pages"),
]

TRANSLATED = re.compile(rb"\b(?:tr|translate|QT_TR_NOOP|QT_TRANSLATE_NOOP)\s*\(")
TRANSLATED_REASON = "by hand: translated string, a new text needs lupdate and the translators"


def tracked_files(root):
    """Return the paths of all files tracked by git, relative to root."""
    out = subprocess.run(["git", "ls-files", "-z"], cwd=root, check=True, capture_output=True)
    return [p for p in out.stdout.decode("utf-8").split("\0") if p]


def skip_reason(path):
    """Return why a file is left alone, or None if its notices are to be updated."""
    for pattern, reason in SKIP:
        if pattern.search(path):
            return reason
    return None


def update_line(line, year, kinds):
    """Return the line with its notices brought up to year; count each kind of change in kinds."""
    def replace(match):
        first = match["first"].decode()
        last = (match["last"] or match["first"]).decode()
        if int(last) >= year:
            return match[0]
        old = f"{first}-{last}" if match["last"] else first
        new = f"{first}-{year}"
        kinds[f"{old} -> {new}"] += 1
        return match["head"] + new.encode() + match["tail"]
    return NOTICE.sub(replace, line)


def main():
    parser = argparse.ArgumentParser(description="Update the OSCAR Team's copyright notices.")
    parser.add_argument("year", type=int, help="the new year, e.g. 2027")
    parser.add_argument("--apply", action="store_true", help="change the files (default: dry run)")
    parser.add_argument("--list", action="store_true", help="name every file that changes")
    args = parser.parse_args()
    if not 2020 <= args.year <= 2099:
        parser.error("the year must be between 2020 and 2099")

    sys.stdout.reconfigure(encoding="utf-8")
    root = Path(subprocess.run(["git", "rev-parse", "--show-toplevel"], check=True,
                               cwd=Path(__file__).resolve().parent,
                               capture_output=True).stdout.decode("utf-8").strip())

    kinds, types, changed = Counter(), Counter(), []
    skipped, unrecognized = {}, []

    for path in tracked_files(root):
        file = root / path
        if file.is_symlink() or not file.is_file():     # a link: its target is listed itself
            continue
        data = file.read_bytes()
        if b"\0" in data or not re.search(rb"oscar team", data, re.IGNORECASE):
            continue

        reason = skip_reason(path)
        file_kinds = Counter()
        lines = data.splitlines(keepends=True)
        for i, line in enumerate(lines):
            if not NOTICE.search(line):
                if reason is None and SUSPECT.search(line):
                    unrecognized.append((path, i + 1, line))
                continue
            line_kinds = Counter()
            new_line = update_line(line, args.year, line_kinds)
            if new_line == line:
                continue
            why = reason or (TRANSLATED_REASON if TRANSLATED.search(line) else None)
            if why:
                skipped.setdefault(why, []).append((path, i + 1))
                continue
            lines[i] = new_line
            file_kinds += line_kinds

        if file_kinds:
            kinds += file_kinds
            types[file.suffix or file.name] += 1
            changed.append((path, file_kinds))
            if args.apply:
                file.write_bytes(b"".join(lines))

    verb = "Changed" if args.apply else "Would change"
    print(f"{verb} {sum(kinds.values())} notices in {len(changed)} files"
          f"{'' if args.apply else ' (dry run, nothing written)'}")
    print("\nBy kind:")
    for kind, count in kinds.most_common():
        print(f"  {count:5}  {kind}")
    print("\nBy file type:")
    for suffix, count in types.most_common():
        print(f"  {count:5}  {suffix}")
    if args.list:
        print("\nFiles:")
        for path, file_kinds in changed:
            print(f"  {path}: {', '.join(file_kinds)}")

    print("\nLeft alone:")
    for reason, places in sorted(skipped.items()):
        print(f"  {len(places):5}  {reason}")
        if args.list or reason.startswith("by hand"):
            for path, number in places:
                print(f"           {path}:{number}")

    print(f"\nLooks like a notice but not recognized: {len(unrecognized)}")
    for path, number, line in unrecognized:
        print(f"  {path}:{number}: {line.decode('utf-8', 'replace').strip()[:110]}")


if __name__ == "__main__":
    main()
