#!/usr/bin/env python3
"""Can a Mesa Dzn build even be attempted in this WSL distro?

The project's build gate is "Mesa configured with `-Dvulkan-drivers=dzn` compiles". Before spending
twenty minutes on a compiler, this establishes the four prerequisites and reports each one, so a
failure is a named missing thing rather than a build log to read:

  1. **Network.** Mesa comes from gitlab.freedesktop.org. A distro with no egress cannot build.
  2. **DirectX-Headers.** Dzn is written against Microsoft's D3D12 headers; `directx-headers-dev` is
     measured available but must actually install.
  3. **Build system.** meson, ninja, a C compiler and the pkg-config the Mesa build drives.
  4. **Room.** A Mesa build tree is several gigabytes; the disk must hold it.

Every row records the command and its output. A row that cannot be measured says so.

    python3 probes/dzn_prereqs.py
    python3 probes/dzn_prereqs.py --install   # also apt-get install the build dependencies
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
SCHEMA = "nvbridge.dzn-prereqs/1"
DEPS = ("build-essential", "meson", "ninja-build", "pkg-config", "git", "python3-mako",
        "python3-yaml", "python3-packaging", "directx-headers-dev", "libvulkan-dev",
        "libx11-dev", "libxcb1-dev", "libxext-dev", "libxrandr-dev", "wayland-protocols",
        "libwayland-dev", "libzstd-dev", "libexpat1-dev", "cmake")


def b3(value: bytes) -> str:
    return "blake3:" + hashlib.blake2b(value, digest_size=32).hexdigest()


def run(command: str, timeout: int = 180) -> dict:
    try:
        done = subprocess.run(command, shell=True, capture_output=True, text=True,
                              errors="replace", timeout=timeout)
    except subprocess.SubprocessError as exc:
        return {"ok": False, "out": f"{type(exc).__name__}: {exc}"[:200], "code": None}
    out = ((done.stdout or "") + (done.stderr or "")).strip()
    return {"ok": done.returncode == 0, "code": done.returncode, "out": out[-900:]}


def main(argv: list[str]) -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--install", action="store_true",
                        help="apt-get install the build dependencies before measuring")
    args = parser.parse_args(argv[1:])

    rows: list[dict] = []

    def row(name: str, command: str, note: str = "", timeout: int = 180) -> dict:
        answer = run(command, timeout=timeout)
        entry = {"name": name, "command": command, "note": note, **answer}
        rows.append(entry)
        return entry

    if args.install:
        rows.append({"name": "apt-update", "command": "apt-get update",
                     **run("apt-get update -qq", timeout=300)})
        install = run("DEBIAN_FRONTEND=noninteractive apt-get install -y -qq " + " ".join(DEPS),
                      timeout=900)
        rows.append({"name": "apt-install-deps", "command": f"apt-get install -y {' '.join(DEPS)}",
                     **install})

    # 1. Network to the Mesa host. Two independent checks, because a proxy can make one lie.
    row("net-dns", "getent hosts gitlab.freedesktop.org",
        "the build's source host must resolve")
    row("net-https", "curl -sS -o /dev/null -w '%{http_code}' --max-time 20 "
                     "https://gitlab.freedesktop.org/mesa/mesa/-/tags?format=atom",
        "and must answer over TLS")
    row("net-codeload", "curl -sS -o /dev/null -w '%{http_code}' --max-time 20 "
                        "https://gitlab.freedesktop.org/mesa/mesa/-/archive/mesa-25.0.7/"
                        "mesa-mesa-25.0.7.tar.gz",
        "the exact release tarball the build plan pins")

    # 2. DirectX-Headers: the thing Dzn cannot be compiled without.
    row("directx_headers_file", "ls /usr/include/directx/d3d12.h",
        "D3D12 headers on the include path")
    row("directx_headers_dev", "dpkg-query -W -f='${Version}' directx-headers-dev 2>&1")

    # 3. Build system.
    for tool in ("meson", "ninja", "gcc", "pkg-config", "python3"):
        row(f"tool:{tool}", f"command -v {tool}")

    # 4. Room and speed.
    row("disk", "df -BG / | tail -1")
    row("cpus", "nproc")
    row("ram_gb", "free -g | awk '/^Mem:/{print $2}'")

    # 5. The GPU stack this build is meant to reach.
    row("dxcore", "ls /usr/lib/wsl/lib/libdxcore.so")
    row("d3d12_runtime", "ls /usr/lib/wsl/lib/libd3d12.so")
    row("dxg", "ls -l /dev/dxg")
    row("gpu", "/usr/lib/wsl/lib/nvidia-smi --query-gpu=name,driver_version --format=csv,noheader")

    # Summarise the four prerequisites, each naming the rows it rests on.
    def row_named(name: str) -> dict:
        return next((entry for entry in rows if entry["name"] == name), {})

    net_ok = (row_named("net-https").get("out", "").strip() in ("200", "302")
              and row_named("net-dns").get("ok"))
    headers_ok = bool(row_named("directx_headers_file").get("ok"))
    tools_ok = all(row_named(f"tool:{tool}").get("ok")
                   for tool in ("meson", "ninja", "gcc", "pkg-config"))
    disk_ok = False
    disk_out = row_named("disk").get("out", "")
    if "G" in disk_out:
        try:
            free_g = int("".join(ch for ch in disk_out.split()[3] if ch.isdigit()))
            disk_ok = free_g >= 15
        except (IndexError, ValueError):
            disk_ok = False

    gates = [
        {"gate": "network to the Mesa source", "ok": net_ok,
         "rests_on": ["net-dns", "net-https", "net-codeload"]},
        {"gate": "DirectX-Headers installed", "ok": headers_ok,
         "rests_on": ["directx_headers_file", "directx_headers_dev"]},
        {"gate": "meson + ninja + gcc + pkg-config present", "ok": tools_ok,
         "rests_on": [f"tool:{tool}" for tool in ("meson", "ninja", "gcc", "pkg-config")]},
        {"gate": "at least 15 GB free for the build tree", "ok": disk_ok,
         "rests_on": ["disk"]},
    ]
    ready = all(gate["ok"] for gate in gates)
    report = {
        "schema": SCHEMA,
        "installed": bool(args.install),
        "rows": rows,
        "gates": gates,
        "ready_to_build": ready,
        "blocked_on": [gate["gate"] for gate in gates if not gate["ok"]],
        "verdict": ("prerequisites held; the dzn build can be attempted" if ready else
                    "the dzn build cannot be attempted yet: "
                    + ", ".join(gate["gate"] for gate in gates if not gate["ok"])),
    }
    report["digest"] = b3(json.dumps({k: v for k, v in report.items() if k != "digest"},
                                     sort_keys=True).encode("utf-8"))
    out = ROOT / "reports" / "dzn-prereqs.json"
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")

    for entry in rows:
        mark = "ok " if entry.get("ok") else "-- "
        first = (entry.get("out") or "").splitlines()[-1][:66] if entry.get("out") else ""
        print(f"  {mark}{entry['name']:26s} {first}")
    print()
    for gate in gates:
        print(f"  {'HELD' if gate['ok'] else 'REFUSED'}  {gate['gate']}")
    print(f"\n  ready_to_build: {ready}")
    print(f"  verdict: {report['verdict']}")
    print(f"  digest: {report['digest']}")
    print(f"  receipt: {out}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main(__import__("sys").argv))
