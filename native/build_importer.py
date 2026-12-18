"""Build the standalone disc helper with MinGW-w64, using pinned local sources."""
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import os
import re
import subprocess

root = Path(__file__).resolve().parents[1]
os.chdir(root / "local")
build = Path("import-build")
build.mkdir(exist_ok=True)
for path, revision in {
    "pspdecrypt": "c156627db7634d395c380c0a9589130f603307fc",
    "openssl": "e04bd3433fd84e1861bf258ea37928d9845e6a86",
    "zlib": "51b7f2abdade71cd9bb0e7a373ef2610ec6f9daf",
}.items():
    head = subprocess.check_output(["git", "-C", path, "rev-parse", "HEAD"], text=True).strip()
    if head != revision:
        raise SystemExit(f"Expected {path} revision {revision}")

# Configure just the portable C DES and SHA components used by the CLI.
header = Path("openssl/include/openssl/opensslconf.h.in").read_text()
header = re.sub(r"\{- if .*?\n-\}", "#define OPENSSL_NO_ASM", header, flags=re.S)
def configure(match):
    line = match[0]
    if "unistd" in line:
        return "<unistd.h>"
    if "rc4_int" in line:
        return "unsigned int"
    return "#define" if "{b64}" in line else "#undef"
header = re.sub(r"\{- .*?-\}", configure, header)
(build/"openssl").mkdir(exist_ok=True)
(build/"openssl/opensslconf.h").write_text(header)
sources = [*Path("pspdecrypt").glob("*.cpp"), *Path("pspdecrypt").glob("*.c"),
           *Path("pspdecrypt/libkirk").glob("*.c")]
sources.extend(map(Path, """
openssl/crypto/mem_clr.c openssl/crypto/des/cbc_enc.c openssl/crypto/des/set_key.c
openssl/crypto/des/des_enc.c openssl/crypto/sha/sha256.c
zlib/adler32.c zlib/crc32.c zlib/inflate.c zlib/inffast.c zlib/inftrees.c zlib/zutil.c
""".split()))

def compile_unit(path):
    obj = build/(path.name+".o")
    compiler = "g++" if path.suffix==".cpp" else "gcc"
    subprocess.run([compiler, "-Iimport-build", "-Ipspdecrypt", "-Iopenssl/include",
                    "-Iopenssl", "-Izlib", "-O2", "-ffunction-sections", "-fdata-sections",
                    "-c", path, "-o", obj], check=True)
    return obj

with ThreadPoolExecutor(6) as pool:
    subprocess.run(["g++", "-static", "-Wl,--gc-sections", "-o", build/"pspdecrypt.exe",
                    *pool.map(compile_unit, sources)], check=True)
