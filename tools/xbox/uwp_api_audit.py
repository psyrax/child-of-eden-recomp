#!/usr/bin/env python3
"""Cross static imports of the Windows build against the UWP supported-API list.

Inputs:
  - a directory of `llvm-readobj --coff-imports <binary>` dumps (UTF-16 or UTF-8),
    one file per binary, named `<binary>.imports.txt`;
  - SupportedAPIs-x64.xml from the Windows App Certification Kit.

Output: a Markdown report listing, per binary, every imported symbol from a system
DLL that the UWP list does not contain. Imports between our own binaries (rex*.dll,
SDL3.dll) are skipped. The VC++ runtime (vcruntime/msvcp/ucrt api-ms-win-crt-*) is
skipped too: UWP apps get it from the VCLibs framework package.

This only sees static imports. Anything loaded with LoadLibrary/GetProcAddress at
run time (d3d12.dll, xinput, SDL3 back ends) must be audited from the source.
"""
import argparse
import re
import sys
import xml.etree.ElementTree as ET
from collections import defaultdict
from pathlib import Path

OWN = re.compile(r"^(rex.*|sdl3)\.dll$", re.I)
CRT = re.compile(r"^(vcruntime140(_1)?(_app)?|msvcp140(_atomic_wait|_1|_2)?(_app)?|ucrtbase|api-ms-win-crt-.*)\.dll$", re.I)


def read_dump(path: Path) -> str:
    raw = path.read_bytes()
    if raw[:2] in (b"\xff\xfe", b"\xfe\xff"):
        return raw.decode("utf-16")
    return raw.decode("utf-8", errors="replace")


def parse_imports(text: str):
    """Yield (dll, symbol) pairs from a llvm-readobj --coff-imports dump."""
    dll = None
    for line in text.splitlines():
        line = line.strip()
        if line.startswith("Name:"):
            dll = line.split(":", 1)[1].strip()
        elif line.startswith("Symbol:") and dll:
            m = re.match(r"(.*?)\s*\((\d+)\)$", line.split(":", 1)[1].strip())
            name, ordinal = (m.group(1), m.group(2)) if m else (line.split(":", 1)[1].strip(), "")
            # Import by ordinal: llvm-readobj prints an empty name and the ordinal.
            yield dll, name or f"#{ordinal}"
        elif line == "}":
            dll = None


def load_supported(xml_path: Path):
    supported = defaultdict(set)  # dll(lower) -> names
    by_name = defaultdict(set)    # name -> dlls
    for api in ET.parse(xml_path).getroot().iter("API"):
        name, mod = api.get("Name"), (api.get("ModuleName") or "").lower()
        supported[mod].add(name)
        by_name[name].add(mod)
        if api.get("Ordinal"):
            supported[mod].add(f"#{api.get('Ordinal')}")
    return supported, by_name


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("dumps", type=Path, help="directory with <binary>.imports.txt files")
    ap.add_argument("supported_xml", type=Path, help="SupportedAPIs-x64.xml from the App Certification Kit")
    args = ap.parse_args()

    if not args.supported_xml.is_file():
        sys.exit(f"missing {args.supported_xml}: copy it from 'Windows Kits/10/App Certification Kit'")
    dumps = sorted(args.dumps.glob("*.imports.txt"))
    if not dumps:
        sys.exit(f"no *.imports.txt in {args.dumps}: run llvm-readobj --coff-imports first")

    supported, by_name = load_supported(args.supported_xml)
    total_sys = 0
    blocked = defaultdict(lambda: defaultdict(set))  # dll -> sym -> binaries
    for dump in dumps:
        binary = dump.name.removesuffix(".imports.txt")
        for dll, sym in parse_imports(read_dump(dump)):
            if OWN.match(dll) or CRT.match(dll):
                continue
            total_sys += 1
            if sym in supported.get(dll.lower(), ()):
                continue
            blocked[dll.upper()][sym].add(binary)

    n = sum(len(s) for s in blocked.values())
    print(f"# UWP API audit (static imports)\n")
    print(f"- binaries: {len(dumps)}; system imports checked: {total_sys}; not in the UWP list: **{n}**\n")
    for dll in sorted(blocked):
        print(f"## {dll} ({len(blocked[dll])})\n")
        for sym in sorted(blocked[dll]):
            alt = sorted(by_name.get(sym, ()))
            note = f" — listed only under {', '.join(alt)}" if alt else ""
            print(f"- `{sym}` ({', '.join(sorted(blocked[dll][sym]))}){note}")
        print()
    return 0


if __name__ == "__main__":
    sys.exit(main())
