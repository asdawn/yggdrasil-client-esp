"""PlatformIO target for a single ESP32 image flashable at offset zero."""
from pathlib import Path
import subprocess

Import("env")


def merge_firmware(source, target, env):
    # Use the same bootloader, partition table and OTA data as the upload target.
    output = Path(env.subst("$BUILD_DIR")) / "firmware-merged.bin"
    command = [
        env.subst("$PYTHONEXE"), env.subst("$OBJCOPY"),
        "--chip", env.subst("$BOARD_MCU"), "merge_bin", "-o", str(output),
    ]
    for offset, path in env["FLASH_EXTRA_IMAGES"]:
        command.extend([offset, env.subst(path)])
    command.extend([env.subst("$ESP32_APP_OFFSET"), str(source[0])])
    subprocess.run(command, check=True)


env.AddCustomTarget(
    "merged", "$BUILD_DIR/${PROGNAME}.bin", merge_firmware,
    title="Build merged ESP32 firmware",
)
