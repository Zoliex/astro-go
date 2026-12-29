#!/usr/bin/env python3
import argparse
import subprocess
import shutil
import glob
import math
import sys
import re
import os
import struct
import time
import zlib

def _default_port():
    if os.name == "nt":
        return "COM3"
    if sys.platform == "darwin":
        return "/dev/cu.usbmodem101"
    return "/dev/ttyACM0"

DEFAULT_TARGET = os.getenv("RG_TOOL_TARGET", "astro-go")
DEFAULT_BAUD = os.getenv("RG_TOOL_BAUD", "1152000")
DEFAULT_PORT = os.getenv("RG_TOOL_PORT", _default_port())
DEFAULT_APPS = os.getenv("RG_TOOL_APPS", "launcher retro-core prboom-go gwenesis fmsx")
PROJECT_NAME = os.getenv("PROJECT_NAME", "Astro-Go")
PROJECT_ICON = os.getenv("PROJECT_ICON", "assets/icon.raw")
PROJECT_APPS = {
  # Project name  Type, SubType, Size
  'launcher':     [0, 16, 1310720],  # 0x140000 (1.25 MB) -> offset 0x010000
  'retro-core':   [0, 16, 1310720],  # 0x140000 (1.25 MB) -> offset 0x150000
  'prboom-go':    [0, 16, 1048576],  # 0x100000 (1.00 MB) -> offset 0x290000
  'gwenesis':     [0, 16, 1310720],  # 0x140000 (1.25 MB) -> offset 0x390000
  'fmsx':         [0, 16, 917504],   # 0x0E0000 (896 KB)  -> offset 0x4D0000
}
# PROJECT_APPS = {}
# for t in glob.glob("*/CMakeLists.txt"):
#     name = os.path.basename(os.path.dirname(t))
#     if name not in PROJECT_APPS:
#         PROJECT_APPS[name] = [0, 0, 0]
def _detect_project_ver():
    env_ver = os.getenv("PROJECT_VER")
    if env_ver:
        return env_ver.strip()
    if os.path.exists("VERSION"):
        try:
            with open("VERSION", "r", encoding="utf-8") as f:
                ver = f.read().strip()
                if ver:
                    return ver
        except OSError:
            pass
    try:
        return subprocess.check_output(
            "git describe --tags --abbrev=5 --dirty --always", shell=True
        ).decode().rstrip()
    except Exception:
        return "unknown"

PROJECT_VER = _detect_project_ver()
FW_FORMAT = "none"

TARGETS = []
for t in glob.glob("components/retro-go/targets/*/config.h"):
    TARGETS.append(os.path.basename(os.path.dirname(t)))

IDF_TARGET = os.getenv("IDF_TARGET", "esp32")
IDF_PATH = os.getenv("IDF_PATH")
if not IDF_PATH:
    exit("IDF_PATH is not defined. Are you running inside esp-idf environment?")

def _idf_tool(rel_parts, fallback):
    candidate = os.path.join(IDF_PATH, *rel_parts)
    if os.path.exists(candidate):
        return candidate
    return fallback

IDF_PY = _idf_tool(("tools", "idf.py"), "idf.py")
IDF_MONITOR_PY = _idf_tool(("tools", "idf_monitor.py"), "idf_monitor.py")
ESPTOOL_PY = _idf_tool(("components", "esptool_py", "esptool", "esptool.py"), "esptool.py")
PARTTOOL_PY = _idf_tool(("components", "partition_table", "parttool.py"), "parttool.py")
GEN_ESP32PART_PY = _idf_tool(("components", "partition_table", "gen_esp32part.py"), "gen_esp32part.py")
NVS_GEN_PY = _idf_tool(("components", "nvs_flash", "nvs_partition_generator", "nvs_partition_gen.py"), "nvs_partition_gen.py")
MKFW_PY = os.path.join("tools", "mkfw.py")


def run(cmd, cwd=None, check=True):
    print(f"Running command: {' '.join(str(c) for c in cmd)}")
    if cmd and str(cmd[0]).endswith(".py") and (os.path.exists(cmd[0]) or os.name == "nt"):
        return subprocess.run([sys.executable, *cmd], shell=False, cwd=cwd, check=check)
    return subprocess.run(cmd, shell=False, cwd=cwd, check=check)


def build_image(apps, output_file, img_type="odroid", fatsize=0, target="unknown", version="unknown"):
    print("Building firmware image with: %s\n" % " ".join(apps))
    args = [MKFW_PY, "--type", img_type, "--name", PROJECT_NAME, "--icon", PROJECT_ICON, "--version", PROJECT_VER]

    if img_type not in ["odroid", "esplay"]:
        print("Building bootloader...")
        bootloader_file = os.path.join(os.getcwd(), list(apps)[0], "build", "bootloader", "bootloader.bin")
        if not os.path.exists(bootloader_file):
            run([IDF_PY, "bootloader"], cwd=os.path.join(os.getcwd(), list(apps)[0]))
        args += ["--target", target, "--bootloader", bootloader_file]

    args += [output_file]

    ota_next_id = 16
    for app in apps:
        part = PROJECT_APPS[app]
        subtype = part[1]
        if part[0] == 0 and (part[1] & 0xF0) == 0x10:  # Rewrite OTA indexes to maintain order
            subtype = ota_next_id
            ota_next_id += 1
        args += [str(part[0]), str(subtype), str(part[2]), app, os.path.join(app, "build", app + ".bin")]
    if fatsize:
        args += ["1", "129", fatsize, "vfs", "none"]

    run(args)


def clean_app(app):
    print("Cleaning up app '%s'..." % app)
    try:
        os.unlink(os.path.join(app, "sdkconfig"))
        os.unlink(os.path.join(app, "sdkconfig.old"))
    except:
        pass
    try:
        shutil.rmtree(os.path.join(app, "build"))
    except:
        pass
    print("Done.\n")


def build_app(app, device_type, with_profiling=False, no_networking=False, is_release=False):
    # To do: clean up if any of the flags changed since last build
    print("Building app '%s'" % app)
    args = [IDF_PY, "app"]
    args.append(f"-DRG_PROJECT_APP={app}")
    args.append(f"-DRG_PROJECT_VER={PROJECT_VER}")
    args.append(f"-DRG_BUILD_TARGET=RG_TARGET_{re.sub(r'[^A-Z0-9]', '_', device_type.upper())}")
    args.append(f"-DRG_BUILD_RELEASE={1 if is_release else 0}")
    args.append(f"-DRG_ENABLE_PROFILING={1 if with_profiling else 0}")
    args.append(f"-DRG_ENABLE_NETWORKING={0 if no_networking else 1}")
    with open("partitions.csv", "w") as f:
        f.write("# This table isn't used, it's just needed to avoid esp-idf build failures.\n")
        f.write("dummy, app, ota_0, 65536, 3145728\n")
    run(args, cwd=os.path.join(os.getcwd(), app))
    print("Done.\n")


def flash_app(app, port, baudrate=1152000):
    os.putenv("ESPTOOL_CHIP", IDF_TARGET)
    os.putenv("ESPTOOL_BAUD", str(baudrate))
    os.putenv("ESPTOOL_PORT", port)
    if not os.path.exists("partitions.bin"):
        print("Reading device's partition table...")
        run([ESPTOOL_PY, "read_flash", "0x8000", "0x1000", "partitions.bin"], check=False)
        run([GEN_ESP32PART_PY, "partitions.bin"], check=False)
    app_bin = os.path.join(app, "build", app + ".bin")
    print(f"Flashing '{app_bin}' to port {port}")
    run([PARTTOOL_PY, "--partition-table-file", "partitions.bin", "write_partition", "--partition-name", app, "--input", app_bin])
    print("Done.\n")


def flash_image(image_file, port, baudrate=1152000):
    os.putenv("ESPTOOL_CHIP", IDF_TARGET)
    os.putenv("ESPTOOL_BAUD", str(baudrate))
    os.putenv("ESPTOOL_PORT", port)
    print(f"Flashing image file '{image_file}' to {port}")
    run([ESPTOOL_PY, "write_flash", "--flash_size", "detect", "0x0", image_file])
    print("Done.\n")


def validate_serial(val):
    if val is None:
        return None
    s = val.strip()
    if not re.match(r"^[A-Za-z0-9._-]{1,31}$", s):
        raise ValueError("Format invalide (1-31 caractères : A-Z, a-z, 0-9, '.', '_', '-')")
    return s


def resolve_serial(cli_serial, required=False):
    if cli_serial is not None:
        return validate_serial(cli_serial)
    if sys.stdin.isatty():
        while True:
            prompt = (
                "Numéro de série à inscrire dans la carte (ex: AG-2026-0001) : "
                if required
                else "Numéro de série à inscrire dans la carte (ex: AG-2026-0001, Entrée pour conserver l'actuel) : "
            )
            raw = input(prompt).strip()
            if not raw:
                if required:
                    print("Le numéro de série est obligatoire.")
                    continue
                return None
            try:
                return validate_serial(raw)
            except ValueError as err:
                print(err)
    if required:
        raise ValueError("Numéro de série requis (--serial <VALEUR>).")
    return None


def flash_serial(serial, port, baudrate=1152000):
    os.putenv("ESPTOOL_CHIP", IDF_TARGET)
    os.putenv("ESPTOOL_BAUD", str(baudrate))
    os.putenv("ESPTOOL_PORT", port)
    csv_path = "nvs_serial.csv"
    bin_path = "nvs_serial.bin"
    print(f"Writing device serial '{serial}' to NVS on {port}...")
    try:
        with open(csv_path, "w", encoding="utf-8", newline="\n") as f:
            f.write("key,type,encoding,value\n")
            f.write("astro,namespace,,\n")
            f.write(f"serial,data,string,{serial}\n")
        run([NVS_GEN_PY, "generate", csv_path, bin_path, "0x4000"])
        if os.path.exists("partitions.bin"):
            run([PARTTOOL_PY, "--partition-table-file", "partitions.bin", "write_partition", "--partition-name", "nvs", "--input", bin_path])
        else:
            run([ESPTOOL_PY, "write_flash", "0x9000", bin_path])
    finally:
        for p in (csv_path, bin_path):
            try:
                os.unlink(p)
            except OSError:
                pass
    print("Done.\n")


def monitor_app(app, port, baudrate=115200):
    print(f"Starting monitor for app {app} on port {port}")
    elf_file = os.path.join(os.getcwd(), app, "build", app + ".elf")
    if os.path.exists(elf_file):
        run([IDF_MONITOR_PY, "--port", port, elf_file])
    else: # We must pass a file to idf_monitor.py but it doesn't have to be valid with -d
        run([IDF_MONITOR_PY, "--port", port, "-d", sys.argv[0]])


parser = argparse.ArgumentParser(description="Astro-Go build tool")
parser.add_argument(
# To do: Learn to use subcommands instead...
    "command", choices=["build-fw", "build-img", "release", "build", "clean", "flash", "monitor", "run", "profile", "install", "set-serial"],
)
parser.add_argument(
    "apps", nargs="*", default="all", choices=["all"] + list(PROJECT_APPS.keys())
)
parser.add_argument(
    "--target", default=DEFAULT_TARGET, choices=set(TARGETS), help="Device to target"
)
parser.add_argument(
    "--no-networking", action="store_const", const=True, help="Build without networking support"
)
parser.add_argument(
    "--port", default=DEFAULT_PORT, help="Serial port to use for flash and monitor"
)
parser.add_argument(
    "--baud", default=DEFAULT_BAUD, help="Serial baudrate to use for flashing"
)
parser.add_argument(
    "--fatsize", help="Add FAT storage partition of provided size (500K, 5M,...) to the built image."
)
parser.add_argument(
    "--serial", help="Numéro de série à inscrire dans la partition NVS (ex: AG-2026-0001)"
)
args = parser.parse_args()

if os.path.exists(f"components/retro-go/targets/{args.target}/env.py"):
    with open(f"components/retro-go/targets/{args.target}/env.py", "rb") as f:
        prev_idf_target = os.getenv("IDF_TARGET")
        exec(f.read())
         # Detect if env.py modified os.environ[IDF_TARGET] instead of IDF_TARGET (old behavior)
        if os.getenv("IDF_TARGET") != prev_idf_target:
            IDF_TARGET = os.getenv("IDF_TARGET")

if os.path.exists(f"components/retro-go/targets/{args.target}/sdkconfig"):
    os.putenv("SDKCONFIG_DEFAULTS", os.path.abspath(f"components/retro-go/targets/{args.target}/sdkconfig"))
os.putenv("IDF_TARGET", IDF_TARGET)

command = args.command
apps = DEFAULT_APPS.split() if "all" in args.apps else args.apps
apps = [app for app in PROJECT_APPS.keys() if app in apps] # Ensure ordering and uniqueness

try:
    if command in ["clean", "release"]:
        print("=== Step: Cleaning ===\n")
        for app in apps:
            clean_app(app)

    if command in ["build", "build-fw", "build-img", "release", "run", "profile", "install"]:
        print("=== Step: Building ===\n")
        for app in apps:
            build_app(app, args.target, command == "profile", args.no_networking, command == "release")

    if command in ["build-fw", "release"]:
        print("=== Step: Packing ===\n")
        if FW_FORMAT in ["odroid", "esplay"]:
            fw_file = ("%s_%s_%s.fw" % (PROJECT_NAME, PROJECT_VER, args.target)).lower()
            build_image(apps, fw_file, FW_FORMAT, args.fatsize, args.target, PROJECT_VER)
        else:
            print("Device doesn't support fw format, try build-img!")

    if command in ["build-img", "release", "install"]:
        print("=== Step: Packing ===\n")
        img_file = ("%s_%s_%s.img" % (PROJECT_NAME, PROJECT_VER, args.target)).lower()
        build_image(apps, img_file, IDF_TARGET, args.fatsize, args.target, PROJECT_VER)

    if command in ["install"]:
        print("=== Step: Flashing entire image to device ===\n")
        # Should probably show a warning here and ask for confirmation...
        serial = resolve_serial(args.serial, required=False)
        img_file = ("%s_%s_%s.img" % (PROJECT_NAME, PROJECT_VER, args.target)).lower()
        flash_image(img_file, args.port, args.baud)
        if serial:
            flash_serial(serial, args.port, args.baud)

    if command in ["flash", "run", "profile"]:
        print("=== Step: Flashing ===\n")
        serial = resolve_serial(args.serial, required=False) if command in ["flash", "run"] else None
        try: os.unlink("partitions.bin")
        except: pass
        for app in apps:
            flash_app(app, args.port, args.baud)
        if serial:
            flash_serial(serial, args.port, args.baud)

    if command in ["set-serial"]:
        print("=== Step: Programming Device Serial ===\n")
        serial = resolve_serial(args.serial, required=True)
        flash_serial(serial, args.port, args.baud)

    if command in ["monitor", "run", "profile"]:
        print("=== Step: Monitoring ===\n")
        monitor_app(apps[0] if len(apps) else "none", args.port)

    print("All done!")

except KeyboardInterrupt as e:
    exit("\n")

except Exception as e:
    exit(f"\nTask failed: {e}")
