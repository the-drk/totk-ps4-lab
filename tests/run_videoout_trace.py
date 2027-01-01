"""Exercise the hosted presentation probe and check its actual mirrored log."""

import os
from pathlib import Path
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from tools.check_videoout import inspect


def main():
    with tempfile.TemporaryDirectory() as directory:
        subprocess.run([sys.argv[1], "2"], check=True,
                       env=dict(os.environ, TOTK_LAB_PROBE_LOG_DIR=directory))
        result = inspect((Path(directory) / "vulkan-present.log").read_text(),
                         mode="hosted-headless", minimum_seconds=2)
        if not result.get("traced"):
            raise SystemExit("missing hosted presentation phase trace")
        print(result)


if __name__ == "__main__":
    main()
