#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Build the Base Expander format-2 package for Digitakt II.

Uses the pinned Elekloader SDK checkout and the official core-dt2 1.2 package.
If no m68k-elf toolchain is on PATH, the build is rerun in Docker with the
repository mounted read-only and the output directory at /out.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import os
import shlex
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent
DEFAULT_ELEKLOADER = ROOT / "tools" / "elekloader"
DEFAULT_CORE = ROOT / "tools" / "core" / "core-dt2-1.2.elemod"
DEFAULT_IMAGE = "modwerk-source-tools:latest"
EXPECTED_CORE_SHA = (
    "c567e4583a2789573ec82574387755992ad08a444acd8d1d1fb8d8709410861b"
)
BASE_MOD = "dt2-base-expander"


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as fh:
        for chunk in iter(lambda: fh.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def mod_version(mod: str) -> str:
    doc = json.loads((ROOT / "mods" / mod / "mod.json").read_text())
    return doc["version"]


def parse_args() -> argparse.Namespace:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument(
        "--stock",
        default=os.environ.get("DT2_STOCK"),
        help="path to Digitakt_II_OS1.17.syx (or set DT2_STOCK)",
    )
    ap.add_argument(
        "--elekloader",
        default=os.environ.get("ELEKLOADER_DIR", str(DEFAULT_ELEKLOADER)),
        help="Elekloader v0.12.1 checkout (default: tools/elekloader)",
    )
    ap.add_argument(
        "--core",
        default=os.environ.get("BE_CORE", str(DEFAULT_CORE)),
        help="official core-dt2 1.2 .elemod package (default: tools/core/core-dt2-1.2.elemod)",
    )
    ap.add_argument(
        "--out",
        default=os.environ.get("BE_OUT", "build/out"),
        help="output directory (default: build/out)",
    )
    ap.add_argument("--in-docker", action="store_true", help=argparse.SUPPRESS)
    args = ap.parse_args()
    if not args.stock:
        ap.error("--stock is required (or set DT2_STOCK)")
    args.stock = Path(args.stock).expanduser().resolve()
    args.elekloader = Path(args.elekloader).expanduser().resolve()
    args.core = Path(args.core).expanduser().resolve()
    args.out = Path(args.out).expanduser().resolve()
    return args


def toolchain_available() -> bool:
    cross = os.environ.get("ELEKLOADER_CROSS", "m68k-elf-")
    gcc = cross + "gcc"
    if os.path.sep in gcc or (os.path.altsep and os.path.altsep in gcc):
        return Path(gcc).is_file()
    return shutil.which(gcc) is not None


def run_in_docker(args: argparse.Namespace) -> int:
    image = os.environ.get("BE_TOOLCHAIN_IMAGE", DEFAULT_IMAGE)
    args.out.mkdir(parents=True, exist_ok=True)
    inner = [
        "python3",
        "/repo/build.py",
        "--in-docker",
        "--stock",
        "/stock/stock.syx",
        "--elekloader",
        "/elekloader",
        "--core",
        "/core/core.elemod",
        "--out",
        "/out",
    ]
    command = [
        "docker",
        "run",
        "--rm",
        "-e",
        "PYTHONPATH=/elekloader",
        "-e",
        "ELEKLOADER_CROSS=m68k-elf-",
        "-v",
        f"{ROOT}:/repo:ro",
        "-v",
        f"{args.out}:/out",
        "-v",
        f"{args.stock}:/stock/stock.syx:ro",
        "-v",
        f"{args.elekloader}:/elekloader:ro",
        "-v",
        f"{args.core}:/core/core.elemod:ro",
        "--workdir",
        "/repo",
        image,
        "bash",
        "-lc",
        "exec " + " ".join(shlex.quote(x) for x in inner),
    ]
    print(f"m68k-elf-gcc not on PATH; running in Docker image {image}")
    return subprocess.run(command).returncode


def collect(env: dict[str, str], args: argparse.Namespace) -> int:
    stock = args.stock
    elekloader = args.elekloader
    core = args.core
    out = args.out

    if not stock.is_file():
        print(f"error: stock firmware not found: {stock}", file=sys.stderr)
        return 2
    if not (elekloader / "elekloader" / "sdk" / "build.py").is_file():
        print(
            f"error: Elekloader checkout not found: {elekloader}", file=sys.stderr
        )
        return 2
    if not core.is_file():
        print(
            f"error: core-dt2 1.2 package not found: {core}\n"
            "  curl -fsSL -o tools/core/core-dt2-1.2.elemod "
            "https://github.com/elekloader/elekloader/releases/download/v0.12.1/"
            "core-dt2-1.2.elemod",
            file=sys.stderr,
        )
        return 2

    core_doc = json.loads(core.read_text())
    if core_doc.get("id") != "core" or core_doc.get("version") != "1.2":
        print(
            f"error: {core} is {core_doc.get('id')} {core_doc.get('version')}, "
            "expected official core 1.2",
            file=sys.stderr,
        )
        return 2
    core_sha = sha256_file(core)
    if core_sha != EXPECTED_CORE_SHA:
        print(
            "warning: core package hash differs from the pinned official release asset\n"
            f"  expected {EXPECTED_CORE_SHA}\n"
            f"  found    {core_sha}"
        )

    out.mkdir(parents=True, exist_ok=True)
    python = sys.executable or "python3"
    elemod = out / f"{BASE_MOD}-{mod_version(BASE_MOD)}.elemod"

    def run(*cmd: str) -> None:
        print("+", " ".join(shlex.quote(str(x)) for x in cmd), flush=True)
        subprocess.run(cmd, cwd=str(ROOT), env=env, check=True)

    print(f"stock    {stock}\n  sha256 {sha256_file(stock)}")
    print(f"tool     {elekloader}")
    print(f"core     {core}\n  sha256 {core_sha}")
    print(f"output   {out}")

    run(
        python,
        "-m",
        "elekloader.sdk.build",
        f"mods/{BASE_MOD}",
        "--stock",
        str(stock),
        "--out",
        str(out),
    )
    run(
        python,
        "-m",
        "elekloader.lint",
        str(elemod),
        "--stock",
        str(stock),
        "--with",
        str(core),
    )
    print(
        f"package  {elemod.name}  sha256 {sha256_file(elemod)}  "
        f"{elemod.stat().st_size} bytes"
    )
    return 0


def main() -> int:
    args = parse_args()
    if not toolchain_available():
        if args.in_docker:
            print(
                "error: m68k-elf-gcc is not on PATH inside the build container",
                file=sys.stderr,
            )
            return 2
        if shutil.which("docker") is None:
            print(
                "error: m68k-elf-gcc is not on PATH and docker was not found",
                file=sys.stderr,
            )
            return 2
        return run_in_docker(args)

    elekloader = args.elekloader
    env = os.environ.copy()
    current = env.get("PYTHONPATH")
    env["PYTHONPATH"] = str(elekloader) + (
        os.pathsep + current if current else ""
    )
    env.setdefault("ELEKLOADER_CROSS", "m68k-elf-")
    return collect(env, args)


if __name__ == "__main__":
    raise SystemExit(main())
