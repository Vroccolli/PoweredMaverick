"""Audit the player archive and optionally check the local first-launch cache."""
import argparse
import hashlib
from pathlib import Path
from zipfile import ZipFile

root = Path(__file__).resolve().parents[1]
cli = argparse.ArgumentParser(description=__doc__)
cli.add_argument("--cache", type=Path, help="Cache/ULUS10091 from a local test run")
opt = cli.parse_args()
with ZipFile(root/"PoweredMaverick-Windows.zip") as archive:
    names = archive.namelist()
    bad = archive.testzip()
    if bad:
        raise SystemExit(f"Damaged entry: {bad}")
    for path in names:
        parts=Path(path).parts
        if not parts or parts[0]!="PoweredMaverick" or ".." in parts:
            raise SystemExit(f"Unexpected path: {path}")
        if Path(path).suffix.lower() not in (".exe",".dll",".txt",".md"):
            raise SystemExit(f"Unexpected file: {path}")
        if set(parts) & {"Saves","Cache","local",".git"}:
            raise SystemExit(f"Private directory: {path}")
    for name in ("PoweredMaverick.exe","Runtime/PoweredUp/PoweredUp.exe",
                 "Runtime/PoweredUp/pspdecrypt.exe","Runtime/MaverickHunterX/MaverickHunterX.exe"):
        if names.count("PoweredMaverick/"+name)!=1:
            raise SystemExit(f"Missing or duplicate: {name}")
    print(f"Checked {len(names)} archive entries")
if opt.cache:
    rows=(root/"native/inputs.txt").read_text().splitlines()
    for row in rows:
        path,_,size,digest=row.split()
        data=(opt.cache/path).read_bytes()
        if len(data)!=int(size) or hashlib.sha256(data).hexdigest()!=digest:
            raise SystemExit(f"Cache mismatch: {path}")
    print(f"Verified {len(rows)} local files")
