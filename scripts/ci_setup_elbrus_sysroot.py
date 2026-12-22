#!/usr/bin/env python3
"""
Builds an MCST Elbrus (e2kv5) cross-compilation sysroot on Ubuntu x86_64 by:
1. Cloning the base MCST lcc sysroot (/opt/mcst/lcc-*/fs) so C/C++20 compiler
   startup objects and libstdc++ headers match lcc/l++ exactly.
2. Resolving & overlaying Qt 6 + X11/XTest/XCB development and runtime RPMs
   from the official ALT Linux p11 e2k port (download.basealt.ru).
3. Relativizing absolute symlinks inside the sysroot and wrapping Qt's e2k
   moc/rcc tools with qemu-e2k-static so CMake AUTOMOC/qt_add_resources run
   transparently with zero host-Qt version mismatch.
"""
import glob
import lzma
import os
import shutil
import stat
import struct
import subprocess
import sys
import urllib.request
from concurrent.futures import ThreadPoolExecutor

BASE_URL = "http://download.basealt.ru/pub/distributions/ALTLinux/ports/e2k/p11"


def load_pkglist(arch: str, pkgs: dict, provides: dict) -> None:
    url = f"{BASE_URL}/{arch}/base/pkglist.classic.xz"
    print(f"[e2k-sysroot] Fetching package index: {url}", flush=True)
    with urllib.request.urlopen(url, timeout=60) as resp:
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

        def gsa(tag: int) -> list:
            if tag not in tags:
                return []
            _, do, cn = tags[tag]
            out, pos = [], st_s + do
            for _ in range(cn):
                end = raw.index(b"\x00", pos)
                out.append(raw[pos:end].decode("utf-8", "replace"))
                pos = end + 1
            return out

        name = gs(1000)
        fn = gs(1000000)
        if name and fn and not name.endswith("-debuginfo"):
            provs = gsa(1047)
            reqs = gsa(1049)
            pkgs[name] = (arch, fn, reqs)
            provides.setdefault(name, []).append(name)
            for pr in provs:
                provides.setdefault(pr, []).append(name)
        off = st_s + hsize


def download_rpm(item: tuple, dl_dir: str) -> str:
    arch, fn = item
    dest = os.path.join(dl_dir, fn)
    if os.path.exists(dest) and os.path.getsize(dest) > 0:
        return dest
    url = f"{BASE_URL}/{arch}/RPMS.classic/{fn}"
    for attempt in range(3):
        try:
            urllib.request.urlretrieve(url, dest)
            return dest
        except Exception as exc:
            if attempt == 2:
                raise RuntimeError(f"Failed to download {url}: {exc}") from exc
    return dest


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


def wrap_qt_tools(sysroot: str, qemu_bin: str) -> None:
    tool_names = {"moc", "rcc", "uic", "qmake", "qmake6", "qtpaths", "qtpaths6"}
    for root, _, files in os.walk(os.path.join(sysroot, "usr")):
        for fname in files:
            if fname not in tool_names:
                continue
            path = os.path.join(root, fname)
            if os.path.islink(path) or fname.endswith(".e2k"):
                continue
            with open(path, "rb") as f:
                magic = f.read(4)
            if magic != b"\x7fELF":
                continue
            orig = path + ".e2k"
            os.rename(path, orig)
            script = (
                "#!/usr/bin/env bash\n"
                f'exec "{qemu_bin}" '
                f'-E LD_LIBRARY_PATH="{sysroot}/usr/lib64:{sysroot}/lib64" '
                f'-L "{sysroot}" '
                f'"{orig}" "$@"\n'
            )
            with open(path, "w", encoding="utf-8") as f:
                f.write(script)
            os.chmod(path, 0o755)
            print(f"[e2k-sysroot] Wrapped Qt tool: {path}", flush=True)


def main() -> None:
    if len(sys.argv) < 2:
        print(f"Usage: {sys.argv[0]} <target-sysroot-dir>", file=sys.stderr)
        sys.exit(2)

    sysroot = os.path.abspath(sys.argv[1])
    stamp = os.path.join(sysroot, ".openamk_e2k_ready")
    if os.path.exists(stamp):
        print(f"[e2k-sysroot] Reusing cached sysroot at {sysroot}", flush=True)
        return

    lcc_fs_candidates = sorted(glob.glob("/opt/mcst/lcc-*/fs"))
    if not lcc_fs_candidates:
        raise RuntimeError("MCST lcc sysroot (/opt/mcst/lcc-*/fs) not found")
    lcc_fs = lcc_fs_candidates[-1]

    qemu_bin = shutil.which("qemu-e2k-static") or "/usr/local/bin/qemu-e2k-static"
    if not os.path.exists(qemu_bin):
        raise RuntimeError(f"qemu-e2k-static not found at {qemu_bin}")

    if os.path.exists(sysroot):
        shutil.rmtree(sysroot)
    print(f"[e2k-sysroot] Cloning base MCST sysroot {lcc_fs} -> {sysroot}", flush=True)
    subprocess.run(["cp", "-a", lcc_fs, sysroot], check=True)

    pkgs, provides = {}, {}
    load_pkglist("noarch", pkgs, provides)
    load_pkglist("e2kv5", pkgs, provides)

    seeds = [
        "glibc-core", "glibc-pthread", "glibc-devel", "glibc-kernheaders",
        "libstdc++6", "libgcc1", "lccrt",
        "qt6-base-devel", "libqt6-core", "libqt6-gui", "libqt6-widgets",
        "libqt6-sql", "libqt6-xml", "libqt6-network", "libqt6-dbus", "libqt6-opengl",
        "libqt6-xcbqpa",
        "libX11-devel", "libXtst-devel", "libxcb-devel", "libXfixes-devel", "libXext-devel",
        "libglvnd-devel", "libOpenGL", "libGLX", "libEGL",
    ]
    skip_prefixes = (
        "rpmlib(", "/bin/", "/sbin/", "/usr/bin/", "python", "perl", "rpm",
        "systemd", "udev", "dbus-tools", "coreutils", "grep", "sed", "gawk",
        "ca-certificates", "shared-mime-info", "xkeyboard-config", "qt6-doc",
        "cmake", "pkgconfig", "gcc", "llvm", "libGLX-mesa", "libEGL-mesa",
        "libgtk+3", "at-spi2", "libat-spi2", "libatk", "libpango", "libcairo",
        "libcups", "libcolord", "libSDL2",
    )

    selected = set()
    queue = list(seeds)
    while queue:
        cur = queue.pop(0)
        cands = provides.get(cur, [])
        if not cands:
            continue
        chosen = cur if cur in pkgs else sorted(
            cands, key=lambda x: (x.endswith("-devel-static"), len(x))
        )[0]
        if chosen in selected:
            continue
        selected.add(chosen)
        _, _, reqs = pkgs[chosen]
        for req in reqs:
            r_base = req.split()[0]
            if any(r_base.startswith(sp) for sp in skip_prefixes):
                continue
            if (
                ".so" in r_base
                or r_base.startswith("lib")
                or r_base.endswith("-devel")
                or "proto" in r_base
                or r_base.startswith("glibc")
            ):
                queue.append(r_base)

    rpm_items = sorted((pkgs[s][0], pkgs[s][1]) for s in selected)
    print(f"[e2k-sysroot] Downloading {len(rpm_items)} RPM packages...", flush=True)
    dl_dir = sysroot + "_rpms"
    os.makedirs(dl_dir, exist_ok=True)
    with ThreadPoolExecutor(max_workers=8) as pool:
        rpm_paths = list(pool.map(lambda it: download_rpm(it, dl_dir), rpm_items))

    print(f"[e2k-sysroot] Extracting {len(rpm_paths)} RPMs into {sysroot}...", flush=True)
    for rpm_path in rpm_paths:
        cmd = f'rpm2cpio "{rpm_path}" | cpio -idmu --quiet'
        subprocess.run(["bash", "-c", cmd], cwd=sysroot, check=True)
    shutil.rmtree(dl_dir, ignore_errors=True)

    fixed = fix_absolute_symlinks(sysroot)
    print(f"[e2k-sysroot] Relativized {fixed} absolute symlinks", flush=True)

    wrap_qt_tools(sysroot, qemu_bin)

    # Verify wrapped moc runs under qemu-e2k-static
    moc_candidates = glob.glob(os.path.join(sysroot, "usr", "**", "moc"), recursive=True)
    moc_bins = [m for m in moc_candidates if os.path.isfile(m) and os.access(m, os.X_OK)]
    if not moc_bins:
        raise RuntimeError("moc executable not found in unpacked Qt6 sysroot")
    res = subprocess.run([moc_bins[0], "-v"], capture_output=True, text=True, check=True)
    print(f"[e2k-sysroot] Verified emulated Qt moc: {res.stdout.strip()} {res.stderr.strip()}", flush=True)

    with open(stamp, "w", encoding="utf-8") as f:
        f.write("ok\n")


if __name__ == "__main__":
    main()
