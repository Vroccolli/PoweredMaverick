"""Restore callback continuations split by the US translation."""
from pathlib import Path


def restore_pause_return(path):
    # The emitter assigns the shared epilogue to 265C4 and ends the 267D8
    # fragment immediately after jalr. Resume there to restore the saved
    # registers and release the 112-byte frame before returning to 1CA54.
    source = path.read_text()
    end = "    PSP_CALL_END(0x000269A0u);\n    }\n"
    boundary = "}\nvoid psp_func_000267D8(void)"
    repaired = end + "    psp_at_000269A0();\n" + boundary
    if repaired in source:
        return
    if source.count(end + boundary) != 1 or "void psp_at_000269A0(void) {" not in source:
        raise ValueError("Unexpected pause callback layout")
    path.write_text(source.replace(end + boundary, repaired))


def restore_victory_return(path):
    # The jalr at 1565C4 returns to 1565CC. That fragment loads the
    # state byte and falls through to 1565D0, which owns the epilogue.
    source = path.read_text()
    end = "    PSP_CALL_END(0x001565CCu);\n    }\n"
    boundary = "}\nvoid psp_func_00156520(void)"
    repaired = end + "    psp_func_001565CC();\n" + boundary
    if repaired in source:
        return
    if source.count(end + boundary) != 1 or "void psp_func_001565CC(void) {" not in source:
        raise ValueError("Unexpected victory callback layout")
    path.write_text(source.replace(end + boundary, repaired))


if __name__ == "__main__":
    restore_pause_return(Path("build/generated/mhx_funcs_017.c"))
    restore_victory_return(Path("build/generated/mhx_funcs_144.c"))
