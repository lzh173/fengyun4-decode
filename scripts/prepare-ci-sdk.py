"""Prepare SatDump 1.2.2 host libraries for CI (no FFTW dependency)."""
from __future__ import annotations
import argparse, hashlib, json, pathlib, shutil, subprocess, urllib.request, zipfile

VERSION = "1.2.2"
BASE = f"https://github.com/SatDump/SatDump/releases/download/{VERSION}/"
ASSETS = {
    "windows": "SatDump-Windows_x64_Portable.zip",
    "linux": "satdump_1.2.2_ubuntu_24.04_amd64.deb",
    "android": "SatDump_Android_1.2.2.apk",
}

def sha256(path: pathlib.Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(1024 * 1024), b""):
            h.update(chunk)
    return h.hexdigest()

def fetch(url: str, dest: pathlib.Path, expected: str | None) -> str:
    if not dest.exists():
        print(f"Downloading {url}", flush=True)
        with urllib.request.urlopen(url, timeout=120) as r, dest.open("wb") as out:
            shutil.copyfileobj(r, out)
    digest = sha256(dest)
    if expected and digest.lower() != expected.lower():
        raise RuntimeError(f"SHA-256 mismatch for {dest.name}: {digest} != {expected}")
    return digest

def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("platform", choices=ASSETS)
    ap.add_argument("--output", default="build/ci-sdk")
    ap.add_argument("--sha256", help="Expected archive SHA-256")
    args = ap.parse_args()
    root = pathlib.Path(args.output).resolve(); root.mkdir(parents=True, exist_ok=True)
    (root / 'include').mkdir(exist_ok=True)
    asset = ASSETS[args.platform]; archive = root / asset
    expected = args.sha256 or None
    sidecar = archive.with_suffix(archive.suffix + ".sha256")
    if not expected and sidecar.exists():
        expected = sidecar.read_text(encoding="utf-8").split()[0]
    digest = fetch(BASE + asset, archive, expected)
    if args.platform == "linux":
        unpacked = root / "deb-root"; shutil.rmtree(unpacked, ignore_errors=True)
        subprocess.run(["dpkg-deb", "-x", str(archive), str(unpacked)], check=True)
        lib = root / "lib"; lib.mkdir(exist_ok=True)
        for stem in ("satdump_core", "satdump_interface"):
            matches = list(unpacked.rglob(f"lib{stem}.so*"))
            if not matches: raise RuntimeError(f"Missing Linux library: {stem}")
            source = sorted(matches, key=lambda p: len(p.name))[0]
            shutil.copy2(source, lib / f"{stem}.so")
            for match in matches:
                shutil.copy2(match, lib / match.name)
    elif args.platform == "android":
        with zipfile.ZipFile(archive) as z:
            out = root / "arm64-v8a"; out.mkdir(exist_ok=True)
            names = set(z.namelist())
            for name in ("libsatdump_core.so", "libsatdump_interface.so"):
                members = [m for m in names if pathlib.PurePosixPath(m).parts[-2:] == ("arm64-v8a", name)]
                if len(members) != 1: raise RuntimeError(f"Expected one APK member for {name}, found {len(members)}")
                (out / name).write_bytes(z.read(members[0]))
    else:
        with zipfile.ZipFile(archive) as z:
            for item in z.infolist():
                if item.is_dir(): continue
                parts = pathlib.PurePosixPath(item.filename.replace("\\", "/")).parts
                if "include" in parts:
                    rel = pathlib.PurePosixPath(*parts[parts.index("include"):])
                elif "bin" in parts:
                    rel = pathlib.PurePosixPath(*parts[parts.index("bin"):])
                elif parts[-1].lower().endswith(".dll"):
                    rel = pathlib.PurePosixPath("bin", parts[-1])
                else: continue
                dst = root.joinpath(*rel.parts); dst.parent.mkdir(parents=True, exist_ok=True); dst.write_bytes(z.read(item))
    (root / "source.json").write_text(json.dumps({"version": VERSION, "asset": asset, "url": BASE + asset, "sha256": digest}, indent=2) + "\n", encoding="utf-8")
    print(f"SDK files ready: {root}", flush=True)

if __name__ == "__main__": main()
