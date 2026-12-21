#!/usr/bin/env python3
"""Build the ModFX Pro Windows release zip from the Release build tree.

Usage:  python3 tools/make_dist.py [--build build]
Output: dist/ModFX-Pro-<version>-win64/           (loose files, same layout as the zip)
        dist/ModFX-Pro-<version>-win64.zip        (deflate, whole folder)
        dist/SHA256SUMS.txt                       (zip, Setup, exe, vst3 binary)

The version comes from `project(ModFXPro VERSION x.y.z ...)` in CMakeLists.txt,
the same line that feeds MFX_VERSION into the plugin. Deterministic zip entry
times (SOURCE_DATE_EPOCH or the exe mtime) are not attempted - timestamps are
whatever the files have - but hashes are always recomputed from the files.
"""
import hashlib
import os
import re
import shutil
import sys
import zipfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def sha256(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def main():
    build = "build"
    args = sys.argv[1:]
    if "--build" in args:
        build = args[args.index("--build") + 1]

    cm = open(os.path.join(ROOT, "CMakeLists.txt"), encoding="utf-8").read()
    m = re.search(r"project\s*\(\s*ModFXPro\s+VERSION\s+([0-9.]+)", cm)
    if not m:
        sys.exit("cannot read the version from CMakeLists.txt")
    ver = m.group(1)

    rel = os.path.join(ROOT, build, "ModFX_artefacts", "Release")
    exe = os.path.join(rel, "Standalone", "ModFX Pro.exe")
    vst3 = os.path.join(rel, "VST3", "ModFX Pro.vst3")
    for p in (exe, vst3):
        if not os.path.exists(p):
            sys.exit("missing build output: %s" % p)

    name = "ModFX-Pro-%s-win64" % ver
    out = os.path.join(ROOT, "dist", name)
    if os.path.isdir(out):
        shutil.rmtree(out)
    os.makedirs(out)

    shutil.copy2(exe, os.path.join(out, "ModFX Pro.exe"))
    shutil.copytree(vst3, os.path.join(out, "ModFX Pro.vst3"))
    for doc in ("README.md", "CHANGELOG.md", "THIRD-PARTY-NOTICES.md", "LICENSE"):
        src = os.path.join(ROOT, doc)
        if not os.path.exists(src):
            sys.exit("missing required release document: %s" % src)
        shutil.copy2(src, os.path.join(out, doc))

    zpath = os.path.join(ROOT, "dist", name + ".zip")
    if os.path.exists(zpath):
        os.remove(zpath)
    files = []
    for dp, _, fns in os.walk(out):
        for fn in sorted(fns):
            full = os.path.join(dp, fn)
            files.append((full, os.path.relpath(full, os.path.join(ROOT, "dist"))))
    files.sort(key=lambda t: t[1].replace("\\", "/"))
    with zipfile.ZipFile(zpath, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as z:
        for full, arc in files:
            z.write(full, arc.replace("\\", "/"))

    # the Inno Setup installer is built from the same Release tree (skip with --no-installer)
    setup_exe = os.path.join(ROOT, "dist", "ModFX-Pro-%s-Setup.exe" % ver)
    # Never leave a Setup from an earlier build beside new binaries/checksums.
    if os.path.exists(setup_exe):
        os.remove(setup_exe)
    if "--no-installer" not in args:
        sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
        import make_installer
        setup_exe = make_installer.main()   # fail closed: no Setup means no release
        if not os.path.exists(setup_exe):
            sys.exit("installer build reported success but output is missing")
    else:
        setup_exe = None

    vst3_inner = os.path.join(out, "ModFX Pro.vst3", "Contents", "x86_64-win", "ModFX Pro.vst3")
    sums = ["%s  %s" % (sha256(zpath), os.path.basename(zpath))]
    files_for_sums = []
    if setup_exe and os.path.exists(setup_exe):
        files_for_sums.append((setup_exe, os.path.basename(setup_exe)))
    files_for_sums += [(os.path.join(out, "ModFX Pro.exe"), "ModFX Pro.exe"),
                       (vst3_inner, "ModFX Pro.vst3/Contents/x86_64-win/ModFX Pro.vst3")]
    for p, arc in files_for_sums:
        sums.append("%s  %s" % (sha256(p), arc))
    with open(os.path.join(ROOT, "dist", "SHA256SUMS.txt"), "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(sums) + "\n")

    # Read back every generated hash instead of trusting the strings we just wrote.
    check_paths = [(zpath, sums[0].split()[0])]
    if setup_exe:
        check_paths.append((setup_exe, sha256(setup_exe)))
    check_paths += [(os.path.join(out, "ModFX Pro.exe"), sha256(os.path.join(out, "ModFX Pro.exe"))),
                    (vst3_inner, sha256(vst3_inner))]
    lines = [line.split(None, 1)[0] for line in sums]
    for (p, expected), recorded in zip(check_paths, lines):
        actual = sha256(p)
        if actual != expected or recorded != actual:
            sys.exit("checksum read-back failed for %s" % p)

    print("version %s" % ver)
    print("zip    %s  %d bytes  sha256 %s" % (zpath, os.path.getsize(zpath), sums[0].split()[0]))
    for line in sums[1:]:
        print("file   %s" % line)
    print("%d files in zip" % len(files))


if __name__ == "__main__":
    main()
