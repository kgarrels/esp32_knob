"""Prepare a PlatformIO Core that the VS Code PlatformIO IDE extension accepts.

The extension refuses conda-based Pythons (pixi's Python is one), so this
creates a plain venv at .pio-core/ from the pixi Python, installs the same
PlatformIO version as the pixi environment, and points
`platformio-ide.customPATH` in .vscode/settings.json at it.

Run via: pixi run setup-vscode
"""

import re
import subprocess
import sys
import venv
from pathlib import Path

import platformio

ROOT = Path(__file__).resolve().parent.parent
CORE_DIR = ROOT / ".pio-core"
BIN_DIR = CORE_DIR / ("Scripts" if sys.platform == "win32" else "bin")
SETTINGS = ROOT / ".vscode" / "settings.json"


def main() -> None:
    print(f"Creating {CORE_DIR} ...")
    venv.EnvBuilder(clear=True, with_pip=True).create(CORE_DIR)

    python = BIN_DIR / ("python.exe" if sys.platform == "win32" else "python")
    spec = f"platformio=={platformio.__version__}"
    print(f"Installing {spec} ...")
    subprocess.check_call([str(python), "-m", "pip", "install", "-q", "--upgrade", "pip", spec])

    text = SETTINGS.read_text()
    path = BIN_DIR.as_posix()
    new, n = re.subn(
        r'("platformio-ide\.customPATH"\s*:\s*)"[^"]*"', lambda m: f'{m.group(1)}"{path}"', text
    )
    if n != 1:
        sys.exit(f"Could not find platformio-ide.customPATH in {SETTINGS}")
    SETTINGS.write_text(new)
    print(f"platformio-ide.customPATH -> {path}")
    print("Done. Reload the VS Code window (Developer: Reload Window).")


if __name__ == "__main__":
    main()
