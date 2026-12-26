"""Materialize pinned sources and build tools locally. Python >= 3.11, no pip."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
os.chdir(ROOT)
CACHE = Path(".cache")
CACHE.mkdir(exist_ok=True)
deps = json.loads(Path("tools/sources.json").read_text(encoding="utf-8-sig"))

def digest(path):
    with path.open("rb") as f:
        return hashlib.file_digest(f, "sha256").hexdigest()

def ensure(name, dep, offline):
    archive = CACHE / name
    target = Path(dep["target"])
    sha = dep["sha256"]
    if not archive.is_file():
        if offline:
            raise FileNotFoundError(f"Missing {archive} in offline mode")
        tmp = archive.with_name(archive.name + ".part")
        subprocess.run(["curl.exe", "--retry", "2", "--connect-timeout", "25",
                        "--max-time", "900", "--proto", "=https", "--proto-redir", "=https",
                        "-fsSL", "-o", str(tmp), dep["url"]], check=True)
        if digest(tmp) != sha:
            raise RuntimeError(f"SHA-256 mismatch, not extracting {tmp}")
        tmp.replace(archive)
    elif digest(archive) != sha:
        raise RuntimeError(f"SHA-256 mismatch for {archive}. Move it aside before retrying.")
    stamp = target / ".rim-archive"
    if stamp.exists() and stamp.read_text().strip() != sha:
        raise RuntimeError(f"Move old source directory aside before updating {target}")
    if not target.exists():
        target.parent.mkdir(exist_ok=True, parents=True)
        with tempfile.TemporaryDirectory(prefix=".extract-", dir=target.parent) as work:
            tmp = Path(work) / "files"
            tmp.mkdir()
            opts = ["--strip-components", "1"] if name.endswith(".tar.gz") else []
            subprocess.run(["tar.exe", "-xf", str(archive), *opts, "-C", str(tmp)], check=True)
            if not (tmp / dep["probe"]).is_file():
                raise RuntimeError(f"Missing {dep['probe']} in {archive}")
            tmp.rename(target)
    if not (target / dep["probe"]).is_file():
        raise RuntimeError(f"Incomplete source folder {target}")
    if not stamp.exists():
        stamp.write_text(sha + "\n", encoding="ascii")
    print(f"Verified {name}  {sha[:12]}")

if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("--offline", action="store_true")
    options = cli.parse_args()
    for archive_name, spec in deps.items():
        ensure(archive_name, spec, options.offline)
