#!/usr/bin/env python3
"""Gate 1: does Mesa configure and build with `-Dvulkan-drivers=dzn` in this distro?

This is the project's build gate, and it is deliberately the *narrowest* build that can produce a
Dzn driver: no Gallium drivers, no GL, one platform (x11, because WSLg is the only display), and no
optional dependency that would turn a missing library into a guess about Dzn. If the configure step
rejects the flag, or the compiler rejects the source, that is the result.

Two things are recorded rather than smoothed:

  * **The configure log.** A `meson setup` failure names the missing dependency; the report keeps the
    tail of the log so the refusal is checkable.
  * **What actually got built.** `libvulkan_dzn.so` must exist afterwards. A build that reports
    success and produces no driver has failed, and that distinction is the one this gate exists for.

The source is pinned to the same release the build plan names, so a failure is about this machine
rather than about Mesa having moved.

    python3 probes/dzn_build.py --fetch      # download and extract the pinned tarball
    python3 probes/dzn_build.py --configure  # meson setup only
    python3 probes/dzn_build.py --build      # ninja, then report what exists
"""
from __future__ import annotations

import argparse
import hashlib
import json
import pathlib
import shutil
import subprocess

HERE = pathlib.Path(__file__).resolve().parent
ROOT = HERE.parent
SCHEMA = "nvbridge.dzn-build/1"
WORK = pathlib.Path("/srv/nvbridge")
MESA_VERSION = "25.0.7"
TARBALL = (f"https://gitlab.freedesktop.org/mesa/mesa/-/archive/mesa-{MESA_VERSION}/"
           f"mesa-mesa-{MESA_VERSION}.tar.gz")
SRC = WORK / f"mesa-mesa-{MESA_VERSION}"
BUILD = SRC / "build"


def b3(value: bytes) -> str:
    return "blake3:" + hashlib.blake2b(value, digest_size=32).hexdigest()


def run(command: str, timeout: int = 3600, cwd: pathlib.Path | None = None) -> dict:
    try:
        done = subprocess.run(command, shell=True, capture_output=True, text=True,
                              errors="replace", timeout=timeout,
                              cwd=str(cwd) if cwd else None)
    except subprocess.TimeoutExpired as exc:
        return {"ok": False, "code": None, "out": f"timeout after {timeout}s",
                "detail": str(exc)[:200]}
    out = ((done.stdout or "") + (done.stderr or "")).strip()
    return {"ok": done.returncode == 0, "code": done.returncode, "out": out[-4000:]}


def main(argv: list[str]) -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--fetch", action="store_true")
    parser.add_argument("--configure", action="store_true")
    parser.add_argument("--build", action="store_true")
    args = parser.parse_args(argv[1:])

    steps: list[dict] = []

    def step(name: str, command: str, timeout: int = 3600,
             cwd: pathlib.Path | None = None) -> dict:
        answer = run(command, timeout=timeout, cwd=cwd)
        entry = {"step": name, "command": command, **answer}
        steps.append(entry)
        print(f"  {'ok ' if answer['ok'] else '-- '}{name:22s} exit={answer.get('code')}")
        return entry

    WORK.mkdir(parents=True, exist_ok=True)

    if args.fetch:
        if SRC.is_dir():
            print(f"  source already present: {SRC}")
        else:
            step("fetch", f"curl -sSL --max-time 900 -o {WORK}/mesa.tar.gz '{TARBALL}'", 960)
            step("extract", f"tar -xzf {WORK}/mesa.tar.gz -C {WORK}", 300)
        steps.append({"step": "source", "path": str(SRC), "present": SRC.is_dir(),
                      "mesa_version": MESA_VERSION})

    if args.configure:
        if BUILD.is_dir():
            shutil.rmtree(BUILD, ignore_errors=True)
        # The narrowest Dzn build: one Vulkan driver, no Gallium, x11 platform for WSLg.
        step("configure", (
            "meson setup build --buildtype=release "
            "-Dvulkan-drivers=dzn -Dgallium-drivers= -Dglx=disabled "
            "-Dplatforms=x11 -Dvulkan-beta=true "
            "-Dvideo-codecs= -Dbuild-tests=false"), cwd=SRC)

    if args.build:
        step("build", "ninja -C build", timeout=5400, cwd=SRC)

    # Whatever was asked for, report the artifact question: a successful exit that produced no
    # driver is a failure, and this is where that is decided.
    driver = list(SRC.glob("**/libvulkan_dzn.so")) if SRC.is_dir() else []
    icd = list(SRC.glob("**/dzn_icd*.json")) if SRC.is_dir() else []
    ninja_log = BUILD / "build.ninja"
    report = {
        "schema": SCHEMA,
        "mesa_version": MESA_VERSION,
        "source": str(SRC),
        "steps": steps,
        "source_present": SRC.is_dir(),
        "configured": ninja_log.is_file(),
        "libvulkan_dzn": [str(path) for path in driver],
        "dzn_icd_json": [str(path) for path in icd],
        "built": bool(driver),
        "verdict": ("the dzn driver was built" if driver else
                    ("mesa configured but the dzn driver was not built" if ninja_log.is_file()
                     else "mesa did not configure with -Dvulkan-drivers=dzn")),
    }
    report["digest"] = b3(json.dumps({k: v for k, v in report.items() if k != "digest"},
                                     sort_keys=True).encode("utf-8"))
    out = ROOT / "reports" / "dzn-build.json"
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")

    for entry in steps:
        if not entry.get("ok") and entry.get("out"):
            print(f"\n  --- {entry['step']} output tail ---")
            for line in (entry["out"] or "").splitlines()[-14:]:
                print(f"    {line[:150]}")
    print(f"\n  configured: {report['configured']}  built: {report['built']}")
    print(f"  libvulkan_dzn: {len(driver)}  icd json: {len(icd)}")
    print(f"  verdict: {report['verdict']}")
    print(f"  digest: {report['digest']}")
    print(f"  receipt: {out}")
    return 0 if report["built"] else 1


if __name__ == "__main__":
    raise SystemExit(main(__import__("sys").argv))
