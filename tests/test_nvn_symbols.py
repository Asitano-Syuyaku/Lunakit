"""Check the SDK imports and the collision renderer's NVN dispatch after building."""
from pathlib import Path
import subprocess

root = Path(__file__).resolve().parents[1]
build = root / "build"
symbols = (root / "syms/nvn.sym").read_text().splitlines()
assert "nvnBootstrapLoader" in symbols
assert not any(line.strip().startswith("pfnc_") for line in symbols)

imports = subprocess.check_output(
    ["llvm-nm", "-D", "-u", build / "smo-lunakit.nss"], text=True
)
assert "pfnc_" not in imports, [line for line in imports.splitlines() if "pfnc_" in line]

obj, = build.rglob("CustomKCollisionServer.cpp.obj")
refs = subprocess.check_output(["llvm-nm", "-C", "-u", obj], text=True).split()
for name in ("BufferGetAddress", "CommandBufferDrawArrays", "MemoryPoolMap"):
    assert f"nvn::pfncpp_nvn{name}" in refs, name
