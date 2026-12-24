"""Compiles tests/<name>.cpp to build/<name>.exe.   python tools/build_probe.py probe|analysis|pictures"""
import os
import subprocess
import sys
from pathlib import Path

root = Path(__file__).resolve().parents[1]
sdk = root.parents[1]
sys.path.insert(0, str(sdk / "tools"))
from build import find_zig  # noqa: E402

name = sys.argv[1] if len(sys.argv) > 1 else "probe"
out = root / "build" / (name + (".exe" if os.name == "nt" else ""))
out.parent.mkdir(exist_ok=True)
sys.exit(subprocess.run(find_zig() + ["c++", "-std=c++17", "-O2", "-Wall", "-Wextra", "-I" + str(root / "src"), "-I" + str(sdk / "framework"),
                                      "-o", str(out), str(root / "tests" / (name + ".cpp"))]).returncode)
