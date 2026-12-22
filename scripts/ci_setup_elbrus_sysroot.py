#!/usr/bin/env python3
"""Overlay ALT p11 e2kv5 Qt and X11 build dependencies on the MCST cross SDK."""
import argparse
import glob
import lzma
import os
import struct
import subprocess
import urllib.request
from concurrent.futures import ThreadPoolExecutor

BASE_URL = "https://download.basealt.ru/pub/distributions/ALTLinux/ports/e2k/p11"


def load_pkglist(arch: str, pkgs: dict) -> None:
    url = f"{BASE_URL}/{arch}/base/pkglist.classic.xz"
    print(f"[e2k-sysroot] Fetching package index: {url}", flush=True)
    with urllib.request.urlopen(url, timeout=180) as resp:
        raw = lzma.decompress(resp.read())

    off = 0
    while off + 16 <= len(raw):
        if raw[off : off + 4] != b"\x8e\xad\xe8\x01":
            break
        _, nidx, hsize = struct.unpack(">III", raw[off + 4 : off + 16])
        idx_s = off + 16
        st_s = idx_s + nidx * 16
        tags = {}
        for i in range(nidx):
            t, ty, do, cn = struct.unpack(">IIII", raw[idx_s + i * 16 : idx_s + (i + 1) * 16])
            tags[t] = (ty, do, cn)

        def gs(tag: int) -> str:
            if tag not in tags:
                return ""
            _, do, _ = tags[tag]
            end = raw.index(b"\x00", st_s + do)
            return raw[st_s + do : end].decode("utf-8", "replace")

        name, filename = gs(1000), gs(1000000)
        if name and filename and not name.endswith("-debuginfo"):
            size = struct.unpack_from(">I", raw, st_s + tags[1000001][1])[0]
            pkgs[name] = (arch, filename, size)
        off = st_s + hsize


def download_rpm(item: tuple, dl_dir: str) -> str:
    arch, filename, size = item
    if os.path.basename(filename) != filename or not filename.endswith(".rpm"):
        raise ValueError(filename)
    dest = os.path.join(dl_dir, filename)
    if os.path.isfile(dest) and os.path.getsize(dest) == size:
        return filename
    url = f"{BASE_URL}/{arch}/RPMS.classic/{filename}"
    for attempt in range(3):
        try:
            with urllib.request.urlopen(url, timeout=180) as response:
                data = response.read()
            if len(data) != size:
                raise RuntimeError(f"Incomplete RPM: {filename}")
            with open(dest, "wb") as f:
                f.write(data)
            return filename
        except Exception as exc:
            if attempt == 2:
                raise RuntimeError(f"Failed to download {url}: {exc}") from exc


def fix_absolute_symlinks(sysroot: str) -> int:
    fixed = 0
    for root, dirs, files in os.walk(sysroot, followlinks=False):
        for entry in dirs + files:
            full = os.path.join(root, entry)
            if os.path.islink(full):
                target = os.readlink(full)
                if target.startswith("/"):
                    real_in_sysroot = os.path.join(sysroot, target.lstrip("/"))
                    rel = os.path.relpath(real_in_sysroot, os.path.dirname(full))
                    os.unlink(full)
                    os.symlink(rel, full)
                    fixed += 1
    return fixed



def main():
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--download", metavar="CACHE")
    mode.add_argument("sysroot", nargs="?")
    args = parser.parse_args()
    cache = args.download or os.path.expanduser("~/e2k-cache")
    if args.download:
        os.makedirs(cache, exist_ok=True)
        pkgs = {}
        for arch in ("noarch", "e2kv5"):
            load_pkglist(arch, pkgs)
        names = """qt6-base-devel libqt6-core libqt6-gui libqt6-sql libqt6-xml libqt6-network
            libqt6-widgets libqt6-dbus libqt6-opengl libX11-devel libX11 libXtst-devel libXtst
            libxcb libxcb-devel libXfixes libXfixes-devel libXext libXext-devel libXau-devel
            libXrender-devel libXi-devel libXi libXau libXrender xorg-proto-devel libglvnd-devel
            libGL-devel libOpenGL libGLX libEGL libglvnd libGL libxkbcommon-devel""".split()
        items = [pkgs[k] for k in names]
        if not pkgs["qt6-base-devel"][1].startswith("qt6-base-devel-6.11."):
            raise RuntimeError("Update the Qt host tools to match the ALT Qt minor version")
        with ThreadPoolExecutor(max_workers=8) as pool:
            paths = list(pool.map(lambda item: download_rpm(item, cache), items))
        print(f"Downloaded {len(paths)} RPMs", flush=True)
        return
    root = os.path.abspath(args.sysroot)
    sdk = sorted(glob.glob("/opt/mcst/lcc-*/fs"))[-1]
    if os.path.exists(root):
        raise FileExistsError(root)
    subprocess.run(["cp", "-a", sdk, root], check=True)
    for rpm in sorted(glob.glob(cache + "/*.rpm")):
        subprocess.run(["bash", "-o", "pipefail", "-c",
                        'rpm2cpio "$1" | cpio --no-absolute-filenames -idmu --quiet',
                        "extract", rpm], cwd=root, check=True)
    fix_absolute_symlinks(root)


if __name__ == "__main__":
    main()
