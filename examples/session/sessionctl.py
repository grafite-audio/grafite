"""Source-tree launcher for the independent GRAFITE SDK CLI."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "python"))
from grafite_client.cli import main

if __name__ == "__main__":
    sys.exit(main())
