"""Stage the native PC build. No game inputs are copied from the build machine."""
from pathlib import Path
import argparse
import shutil

ROOT = Path(__file__).resolve().parents[1]
DLLS = ("avcodec-61.dll", "avutil-59.dll", "swresample-5.dll")

def export(native, importer):
    target = ROOT / "Runtime/PoweredUp"
    source = native / "local"
    files = {name: source/name for name in DLLS}
    files.update({"PoweredUp.exe": source/"AllCharacters.exe", "pspdecrypt.exe": importer})
    for path in files.values():
        if not path.is_file():
            raise FileNotFoundError(path)
    target.mkdir(parents=True, exist_ok=True)
    for name, path in files.items():
        shutil.copyfile(path, target/name)

if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("native", type=Path)
    cli.add_argument("importer", type=Path)
    args = cli.parse_args()
    export(args.native, args.importer)
