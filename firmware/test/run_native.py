"""Run the same portable Unity suite with CXX, g++, clang++, or local Zig.

Usage: python firmware/test/run_native.py [--zig PATH]
PlatformIO downloads Unity/ArduinoJson once if unavailable (no device access).
"""
import argparse
import os
from pathlib import Path
import shlex
import shutil
import subprocess
import sys

root = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser()
parser.add_argument("--zig", type=Path)
args = parser.parse_args()
zig = args.zig or root.parent / ".tools/zig-x86_64-windows-0.15.2/zig.exe"
if os.environ.get("CXX"):
    compiler = shlex.split(os.environ["CXX"])
elif args.zig or (os.name == "nt" and zig.is_file()):
    compiler = [str(zig.resolve()), "c++"]
else:
    compiler = [shutil.which("g++") or shutil.which("clang++") or "g++"]
unity = root / ".pio/libdeps/native/Unity/src"
json_candidates = [root / ".pio/libdeps" / env / "ArduinoJson/src" for env in ("native", "lolin32_dht22_alwayson")]
if not (unity / "unity.c").is_file() or not any(p.is_dir() for p in json_candidates):
    subprocess.run(["pio", "pkg", "install", "-d", str(root), "-e", "native", "--library", "throwtheswitch/Unity@2.6.1", "--library", "bblanchon/ArduinoJson@6.21.5"], check=True)
json = next(p for p in json_candidates if p.is_dir())
build = root / ".pio/native-runner"
build.mkdir(parents=True, exist_ok=True)
binary = build / ("firmware-tests.exe" if os.name == "nt" else "firmware-tests")
sources = [
    root / "src/sensors/temperature_logger.cpp",
    root / "src/storage/reliability.cpp",
    root / "src/telemetry/wire_protocol.cpp",
]
sources += [root / "test/test_temperature_logger/test_main.cpp", unity / "unity.c"]
include_dirs = [
    root / "src",
    root / "src/app",
    root / "src/config",
    root / "src/platform",
    root / "src/sensors",
    root / "src/storage",
    root / "src/telemetry",
    unity,
    json,
]
command = compiler + ["-x", "c++", "-std=c++17", "-Wall", "-Wextra", "-DUNITY_INCLUDE_DOUBLE"]
command += ["-I" + str(path) for path in include_dirs]
command += [str(p) for p in sources] + ["-o", str(binary)]
print("Compiling native firmware tests with", compiler, flush=True)
subprocess.run(command, check=True)
result = subprocess.run([str(binary)])
if result.returncode == 0:
    fixture = subprocess.check_output([str(binary), "--emit-fixture"], text=True)
    destination = root / "test/fixtures/serialized-reading.json"
    destination.parent.mkdir(parents=True, exist_ok=True)
    destination.write_text(fixture, encoding="utf-8")
sys.exit(result.returncode)
