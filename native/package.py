"""Build the offline player ZIP from an explicit list. Never walk Runtime or Cache."""
from pathlib import Path
from zipfile import ZipFile, ZIP_DEFLATED
from export_powered import ROOT, DLLS

files = [
    "PoweredMaverick.exe", "ISOs/README.txt", "README.md", "native/LICENSE-psprecomp.txt",
    "notices/pspdecrypt.txt", "notices/OpenSSL.txt", "notices/zlib.txt",
    "Runtime/MaverickHunterX/MaverickHunterX.exe",
    "Runtime/PoweredUp/PoweredUp.exe", "Runtime/PoweredUp/pspdecrypt.exe",
    *("Runtime/PoweredUp/"+dll for dll in DLLS),
]
out = ROOT / "PoweredMaverick-Windows.zip"
stage = ROOT / "local"/"player.zip"
stage.parent.mkdir(exist_ok=True)
with ZipFile(stage, "w", ZIP_DEFLATED) as package:
    for name in files:
        package.write(ROOT/name, "PoweredMaverick/"+name)
stage.replace(out)
