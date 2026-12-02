"""Run the capability probe inside the Debian WSL distro.

This is a kit-dispatched script: `Dispatch._run_script` invokes it as a file, and it in turn carries
the probe into WSL. Keeping the WSL call in one place means the measurement has a single origin and
the kit's receipt names it.

    python probes/wsl_probe.py
"""
from __future__ import annotations

import json
import pathlib
import subprocess
import sys

HERE = pathlib.Path(__file__).resolve().parent
SCRIPT = HERE / "wsl_capability.sh"
DISTRO = "Debian"


def main() -> int:
    script = SCRIPT.read_text(encoding="utf-8")
    done = subprocess.run(["wsl", "-d", DISTRO, "--", "bash", "-s"],
                          input=script.encode("utf-8"), capture_output=True, timeout=180)
    text = (done.stdout or b"").decode("utf-8", errors="replace")
    rows = {}
    for line in text.splitlines():
        if ":" in line:
            key, value = line.split(":", 1)
            rows[key.strip()] = value.strip()
    out = {
        "schema": "nvbridge.wsl-probe/1",
        "distro": DISTRO,
        "exit": done.returncode,
        "rows": rows,
        "stderr": (done.stderr or b"").decode("utf-8", errors="replace")[-600:],
    }
    target = HERE.parent / "reports" / "wsl-probe.json"
    target.parent.mkdir(parents=True, exist_ok=True)
    target.write_text(json.dumps(out, indent=2) + "\n", encoding="utf-8")
    for key, value in rows.items():
        print(f"  {key:18s} {value}")
    print(f"  receipt: {target}")
    return 0 if done.returncode == 0 else 1


if __name__ == "__main__":
    raise SystemExit(main())
