"""Regression checks for the current US startup path."""
from pathlib import Path
import subprocess
import hashlib
import time

root = Path(__file__).resolve().parent
exe = root / "build/MaverickHunterX.exe"

def run(mode, code, markers, *args):
    result = subprocess.run([exe, mode, *args], stdout=subprocess.PIPE,
                            stderr=subprocess.STDOUT, text=True, encoding="utf-8", errors="replace", timeout=90)
    log = result.stdout
    if result.returncode != code or any(marker not in log for marker in markers):
        raise SystemExit(f"{mode} unexpected exit {result.returncode} or trace\n{log[-1800:]}")
    print(mode, "matched expected exit", code)
    return log

run("--check", 0, ["230 constructor targets registered."])
run("--check-disc", 0, ["Disc check passed"])
for i in range(2):
    log = run("--boot", 2, [
        "Verified ULUS10068 disc, read only.", "disc0: active",
        "Cleared 480 x 272", "Worker 513 signalled",
        "Disc path disc0:/PSP_GAME/USRDIR/rockx_pack.dat",
        "Verified archive index in guest memory at 0022EF40 (552 bytes)",
        "Worker 514 signalled", "Disc path disc0:/PSP_GAME/USRDIR/module/sc_sascore.prx",
        "HLE module start disc0:/PSP_GAME/USRDIR/module/sc_sascore.prx",
        "HLE module start disc0:/PSP_GAME/USRDIR/module/psmf.prx",
        "Disc read 336 bytes (888 total)", "Import FF5940B6",
        "Sound timer handler 00119480", "Silent SAS grain 256 voices 32",
        "Worker 516 waiting for semaphore 278", "Worker 515 signalled the main thread.",
        "GE cleared buffer 00088000", "GE cleared buffer 00000000",
        "Disc read 131072 bytes (263032 total)", "Dialog options 00000001: This game contains an Autosave feature.",
        "Savedata result 801103C7", "Volatile SYSTEM.DAT stored 52 bytes",
        "Retiring worker 515 entry 0001E674", "GE list 52 completed",
        "Guest memory faults: 0", "Stopped at unhandled firmware import 682A619B, return 00110004"
    ])
    if log.count("HLE module start ") != 7 or log.count("Import 3251EA56") < 9 or log.count("Import 6AD345D7  ra=001194E0") < 2:
        raise SystemExit("Unexpected firmware module or asynchronous poll count")
    (root / f"build/boot-{i+1}.log").write_text(log, encoding="utf-8")
print("Both boots reached sceMpegInit after creating volatile system data.")
started=time.time_ns()
log=run("--probe",0,[
    "Probe: MPEG decoder unavailable", "Probe: ATRAC unavailable",
    "Pad frame 370 buttons 0008", "Pad frame 505 buttons 0010",
    "Pad frame 540 buttons 4000", "Reached list 610. Guest memory faults: 0",
], "610", "370-375=8,505-508=10,540-545=4000")
(root/"build/menu.log").write_text(log,encoding="utf-8")
# Reference captures from the inspected US build, including the 480x272 BMP header.
for frame,expected in [(420,"c073b7abe849ec98c41d99a97cd8ddc910b2d8e2f3ed7321e467b02a6d45fb09"),
                       (600,"a119e7ee327fe4e6c14a124f9019a8f0e880dc46f2e5557dd7daca82f25dc636")]:
    path=root/f"build/frame-{frame:04d}.bmp"
    if path.stat().st_mtime_ns<started or hashlib.sha256(path.read_bytes()).hexdigest()!=expected:
        raise SystemExit(f"Review changed or stale capture {path}")
print("Title and difficulty screen images matched.")
