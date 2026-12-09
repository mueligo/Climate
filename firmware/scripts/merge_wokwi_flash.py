from pathlib import Path
import subprocess
import sys

Import("env")  # type: ignore[name-defined]


def merge_wokwi_flash(source, target, env):
    build_dir = Path(env.subst("$BUILD_DIR"))
    packages_dir = Path(env.subst("$PROJECT_PACKAGES_DIR"))
    bootloader = build_dir / "bootloader.bin"
    partitions = build_dir / "partitions.bin"
    firmware = build_dir / "firmware.bin"
    littlefs = build_dir / "littlefs.bin"
    boot_app0 = packages_dir / "framework-arduinoespressif32" / "tools" / "partitions" / "boot_app0.bin"
    esptool = packages_dir / "tool-esptoolpy" / "esptool.py"
    output = build_dir / "wokwi-flash.bin"

    missing = [p for p in (bootloader, partitions, firmware, boot_app0, esptool) if not p.exists()]
    if missing:
        raise RuntimeError("Missing files for Wokwi flash merge: " + ", ".join(str(p) for p in missing))

    parts = [
        "0x1000", str(bootloader),
        "0x8000", str(partitions),
        "0xe000", str(boot_app0),
        "0x10000", str(firmware),
    ]
    if littlefs.exists():
        parts += ["0x290000", str(littlefs)]

    subprocess.check_call([
        sys.executable,
        str(esptool),
        "--chip", "esp32",
        "merge_bin",
        "-o", str(output),
        "--flash_mode", "dio",
        "--flash_freq", "40m",
        "--flash_size", "4MB",
        *parts,
    ])
    suffix = " with LittleFS" if littlefs.exists() else " without LittleFS image"
    print(f"Wokwi flash image{suffix}: {output}")


env.AddPostAction("$BUILD_DIR/${PROGNAME}.bin", merge_wokwi_flash)
