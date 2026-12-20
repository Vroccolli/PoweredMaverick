"""Build the read-only disc table from the same US ISO used at runtime."""
import hashlib
import json
from pathlib import Path
import subprocess
import sys

iso = Path(__file__).resolve().parents[1] / "Mega Man - Maverick Hunter X (USA).iso"
inspector = Path(r"V:\PoweredRock-backups\decomm-2026-12-06\workspace\tools\inspect_iso.py")
with iso.open("rb") as stream:
    digest = hashlib.file_digest(stream, "sha256").hexdigest()
    if digest != "da9d4b1a4af58a8e7b4fab325dcc95c44df7e2124f9b1edbf4284491bc69db27":
        raise ValueError("Wrong ULUS10068 disc")
    info = json.loads(subprocess.check_output([sys.executable, inspector, iso]))
    entries = info["entries"]
    if info["volume"]["logical_block_size_bytes"] != 2048 or len(entries) != 31:
        raise ValueError("Unexpected ISO layout")
    rows = []
    for e in entries:
        offset, size = 2048 * e["lba"], e["size_bytes"]
        if offset + size > iso.stat().st_size:
            raise ValueError(e["path"])
        rows.append('{%s,%d,%d,%d},\n' % (json.dumps("disc0:" + e["path"]), e["lba"], size, e["directory"]))
        if e["path"].endswith("/rockx_pack.loc"):
            stream.seek(offset)
            archive_index = stream.read(size)
            print(e, hashlib.sha256(archive_index).hexdigest())
Path("files.inc").write_text("".join(rows))
Path("disc_config.h").write_text(
    '#define DISC_PATH L' + json.dumps(str(iso)) + '\n#define DISC_SHA256 "' + digest + '"\n'
    + 'static const unsigned char expected_index[] = {' + ','.join(map(str, archive_index)) + '};\n')
