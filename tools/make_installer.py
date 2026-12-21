#!/usr/bin/env python3
"""Build the ModFX Pro installer with Inno Setup (ISCC).

Usage: python3 tools/make_installer.py
Output: dist/ModFX-Pro-<version>-Setup.exe (version read from CMakeLists.txt)

ISCC is looked up in the standard per-user Inno Setup 6 location, the Program
Files location, and on PATH; set INNO_ISCC to override.
"""
import hashlib
import glob
import os
import re
import shutil
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def find_iscc():
    cands = [os.environ.get("INNO_ISCC", "")]
    cands += [
        os.path.expandvars(r"%LOCALAPPDATA%\Programs\Inno Setup 6\ISCC.exe"),
        r"C:\Program Files (x86)\Inno Setup 6\ISCC.exe",
        r"C:\Program Files\Inno Setup 6\ISCC.exe",
    ]
    w = shutil.which("ISCC.exe") or shutil.which("iscc")
    if w:
        cands.append(w)
    for c in cands:
        if c and os.path.exists(c):
            return c
    sys.exit("ISCC.exe (Inno Setup 6) not found - install Inno Setup 6 or set INNO_ISCC")


def sha256(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def read_version():
    cm = open(os.path.join(ROOT, "CMakeLists.txt"), encoding="utf-8").read()
    m = re.search(r"project\s*\(\s*ModFXPro\s+VERSION\s+([0-9.]+)", cm)
    if not m:
        sys.exit("cannot read the version from CMakeLists.txt")
    return m.group(1)


def find_vcredist():
    """Locate Microsoft's official x64 VC++ 2015-2022 redistributable."""
    env = os.environ.get("MFX_VCREDIST", "")
    if env:
        if os.path.exists(env):
            return env
        sys.exit("MFX_VCREDIST does not exist: %s" % env)
    patterns = [
        r"C:\Program Files\Microsoft Visual Studio\*\*\VC\Redist\MSVC\*\vc_redist.x64.exe",
        r"C:\Program Files (x86)\Microsoft Visual Studio\*\*\VC\Redist\MSVC\*\vc_redist.x64.exe",
    ]
    hits = []
    for pattern in patterns:
        hits.extend(glob.glob(pattern))
    hits = sorted(set(hits), key=lambda p: os.path.getmtime(p), reverse=True)
    if not hits:
        sys.exit("vc_redist.x64.exe not found. Install the Visual Studio C++ workload or set MFX_VCREDIST to Microsoft's official vc_redist.x64.exe.")
    return hits[0]


def main():
    ver = read_version()
    iscc = find_iscc()
    vcredist = find_vcredist()
    iss = os.path.join(ROOT, "installer", "ModFXPro.iss")
    r = subprocess.run([iscc, "/Qp", "/DAppVersion=" + ver, "/DVCRedistPath=" + vcredist, iss], cwd=ROOT,
                       stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True,
                       encoding="utf-8", errors="replace")
    if r.returncode != 0:
        print(r.stdout)
        sys.exit("ISCC failed with exit code %d" % r.returncode)
    exe = os.path.join(ROOT, "dist", "ModFX-Pro-%s-Setup.exe" % ver)
    if not os.path.exists(exe):
        sys.exit("ISCC succeeded but %s is missing" % exe)
    print("vcredist %s  %d bytes" % (vcredist, os.path.getsize(vcredist)))
    print("installer %s  %d bytes  sha256 %s" % (exe, os.path.getsize(exe), sha256(exe)))
    return exe


if __name__ == "__main__":
    main()
