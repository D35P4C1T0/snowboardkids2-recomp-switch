#!/usr/bin/env python3
"""Stage the Switch SD-card layout and build snowboardkids2-switch.zip."""

from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import zipfile

REPO = Path(__file__).resolve().parents[1]
BUILD = REPO / "build/switch/full"
APP = Path("switch/snowboardkids2-recompiled")
NRO_NAME = "snowboardkids2-recompiled.nro"
ARCHIVE = BUILD / "snowboardkids2-switch.zip"
ROM_MAGICS = (b"\x80\x37\x12\x40", b"\x37\x80\x40\x12", b"\x40\x12\x37\x80")


def tracked_files(root: Path, *paths: str) -> list[Path]:
    out = subprocess.check_output(
        ["git", "-C", str(root), "ls-files", "-z", "--", *paths]
    )
    return [Path(p.decode()) for p in out.split(b"\0") if p]


def collect_payload() -> dict[Path, bytes]:
    nro_path = BUILD / NRO_NAME
    if not nro_path.is_file():
        raise FileNotFoundError(f"Missing {nro_path}; run scripts/switch-build.sh first.")

    files: dict[Path, bytes] = {APP / NRO_NAME: nro_path.read_bytes()}

    # Shared theme assets from lib/recomp-theme/assets/
    theme_root = REPO / "lib/recomp-theme"
    if (theme_root / "assets").is_dir():
        for rel in tracked_files(theme_root, "assets"):
            files[APP / rel] = (theme_root / rel).read_bytes()

    # Repository tracked assets/ and recompcontrollerdb.txt
    for rel in tracked_files(REPO, "assets", "recompcontrollerdb.txt"):
        data = (REPO / rel).read_bytes()
        if data[:4] in ROM_MAGICS:
            raise ValueError(f"Refusing to package ROM data: {rel}")
        files[APP / rel] = data

    return files


def main() -> int:
    files = collect_payload()
    stage = BUILD / "sdcard"
    with tempfile.TemporaryDirectory(prefix="pkg-", dir=BUILD) as tmp:
        tmp_path = Path(tmp)
        new_stage = tmp_path / "sdcard"
        new_zip = tmp_path / ARCHIVE.name
        with zipfile.ZipFile(new_zip, "w", zipfile.ZIP_DEFLATED) as zf:
            for rel, data in sorted(files.items()):
                dst = new_stage / rel
                dst.parent.mkdir(parents=True, exist_ok=True)
                dst.write_bytes(data)
                info = zipfile.ZipInfo(rel.as_posix())
                info.external_attr = 0o100644 << 16
                zf.writestr(info, data, compress_type=zipfile.ZIP_DEFLATED)

        if stage.exists():
            shutil.rmtree(stage)
        new_stage.rename(stage)
        new_zip.replace(ARCHIVE)

    print(f"Switch SD-card package: {stage / APP}")
    print(f"Switch SD-card archive: {ARCHIVE}")
    print("Copy your own supported NTSC-U 1.1 ROM to the SD card as snowboardkids2.z64.")
    return 0


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except Exception as exc:
        print(f"error: {exc}", file=sys.stderr)
        raise SystemExit(1)
