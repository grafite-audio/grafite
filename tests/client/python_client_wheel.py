"""Build/install a pure Python wheel offline when packaging tools exist."""
import importlib.util
from importlib.metadata import version
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import zipfile


def require(condition, message):
    if not condition:
        raise RuntimeError(message)


def main():
    source = Path(__file__).resolve().parents[2]
    required = ("pip", "setuptools", "wheel")
    available = all(importlib.util.find_spec(name) is not None for name in required)
    if available:
        available = int(version("setuptools").split(".")[0]) >= 61
    if not available:
        if os.environ.get("GRAFITE_REQUIRE_WHEEL_TEST") == "1":
            raise RuntimeError("required wheel build tools unavailable")
        print("SKIP: optional Python wheel build tools unavailable")
        return 77
    os.environ["PIP_DISABLE_PIP_VERSION_CHECK"] = "1"
    with tempfile.TemporaryDirectory() as temp:
        root = Path(temp)
        project = root / "project"
        project.mkdir()
        (project / "docs/guides").mkdir(parents=True)
        for name in ("pyproject.toml", "LICENSE", "docs/guides/client.md"):
            shutil.copyfile(source / name, project / name)
        shutil.copytree(source / "python/grafite_client",
                        project / "python/grafite_client",
                        ignore=shutil.ignore_patterns("__pycache__"))
        dist = root / "dist"
        prefix = root / "installed"
        subprocess.run([sys.executable, "-m", "pip", "wheel", "--no-deps",
                        "--no-build-isolation", "--no-index",
                        "--wheel-dir", str(dist), str(project)], check=True)
        wheels = list(dist.glob("grafite_client-*-py3-none-any.whl"))
        require(len(wheels) == 1, "expected exactly one pure Python wheel")
        with zipfile.ZipFile(wheels[0]) as z:
            names = z.namelist()
            require(all(n.startswith("grafite_client/") or
                        (n.startswith("grafite_client-") and ".dist-info/" in n)
                        for n in names), "unexpected wheel contents")
            metadata = next(n for n in names if n.endswith(".dist-info/METADATA"))
            require(b"\nRequires-Dist:" not in z.read(metadata), "runtime dependencies")
            entry = next(n for n in names if n.endswith(".dist-info/entry_points.txt"))
            require(b"grafite-sessionctl = grafite_client.cli:main" in z.read(entry),
                    "missing installed CLI entry point")
        subprocess.run([sys.executable, "-m", "pip", "install", "--no-deps",
                        "--no-index", "--target", str(prefix), str(wheels[0])],
                       check=True)
        relocated = root / "relocated installation"
        prefix.rename(relocated)
        subprocess.run([sys.executable, "-I", str(source / "tests/client/python_client_daemon.py"),
                        sys.argv[1], sys.argv[2], str(relocated)], check=True)
    return 0


if __name__ == "__main__":
    sys.exit(main())
