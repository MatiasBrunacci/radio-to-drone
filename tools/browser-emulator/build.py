"""Build the Radio To Drone local browser emulator from staged firmware."""
import os
from pathlib import Path
import runpy
import shlex
import shutil
import subprocess
import zlib
import sys
import tomllib

sys.dont_write_bytecode = True
from integrate import integrate_page, integrate_worklet

SOURCE = Path(__file__).resolve().parent
SITE = SOURCE.parent
STAGED = Path(sys.argv[1])
BASE = STAGED / "base"
APP = STAGED / "app"
OUTPUT = SITE / "dist" / "emulator"
VERSION = (STAGED / "VERSION").read_text().strip()

def compile_wasm():
    tool = os.environ.get("WASI_CC", "clang")
    sysroot = os.environ.get("WASI_SYSROOT")
    flags = ["--target=wasm32-wasip1", "-mexec-model=reactor"]
    if sysroot:
        flags.append(f"--sysroot={sysroot}")
    flags += shlex.split(os.environ.get("WASI_FLAGS", ""))
    includes = [BASE / d for d in ("web/emu", "host", "device", "include", "lib")]
    includes += [APP, APP / "build" / "gen"]
    config = tomllib.loads((APP / "fm1.toml").read_text())
    includes += [APP / d for d in config.get("include", [])]
    common = [
        "-O2", "-ffp-contract=off", "-std=gnu99",
        "-DPLAT_HOST", "-DPLAT_WEB", "-DFM1B_WIFI=1",
        f'-DAPP_VERSION="{VERSION.upper()}"', *[f"-I{d}" for d in includes],
    ]
    units = sorted({path for pattern in config.get("o2", []) for path in APP.glob(pattern)})
    objects = []
    for unit in units:
        output = APP / "build" / (unit.stem + ".o")
        extra = list(config.get("o2_cflags", []))
        for header in config.get("o2_include", []):
            extra += ["-include", str(APP / header)]
        subprocess.run([tool, *flags, *common, *extra, f"-I{unit.parent}", "-c", str(unit), "-o", str(output)], check=True)
        objects.append(str(output))
    exports = [
        "-Wl,--export-dynamic", "-Wl,--export=web_demo_buffer", "-Wl,--initial-memory=33554432",
        "-Wl,-z,stack-size=1048576", "-Wl,--strip-all",
    ]
    subprocess.run([tool, *flags, *common, *exports, str(SOURCE / "browser.c"), *objects,
                    "-o", str(OUTPUT / "app.wasm")], check=True)

def build():
    OUTPUT.mkdir(parents=True, exist_ok=True)
    (APP / "radio_build_version.h").write_text(
        f'#define RADIO_TO_DRONE_VERSION "{VERSION.upper()}"\n'
        '#define RADIO_TO_DRONE_REVISION "LOCAL"\n', encoding="ascii")
    # Keep the host fixture for native tests and substitute browser transport only in the staged build.
    app_source = APP / "app.c"
    app = app_source.read_text()
    start = app.index("int radio_net_start(", app.index("/* Host UI fixture"))
    end = app.index("#endif", start)
    app_source.write_text(app[:start] + "#ifndef PLAT_WEB\n" + app[start:end] + "#endif\n" + app[end:])
    # Run the existing generator and use the WASI compiler in its web build phase.
    sys.path.insert(0, str(BASE / "tools"))
    build_tool = runpy.run_path(str(BASE / "tools" / "build.py"))
    build_tool["main"].__globals__["build_web"] = compile_wasm
    sys.argv = ["build.py", str(APP), "--web"]
    build_tool["main"]()
    for file in ("app.js", "app_worklet.js", "emulator.css"):
        shutil.copyfile(SOURCE / file, OUTPUT / file)
    subprocess.run([sys.executable, str(STAGED / "tools" / "live_catalog.py"),
                    "build", str(OUTPUT / "stations.bin")], check=True)
    # Keep a versioned recovery copy for SCAN RADIOS across catalog updates.
    catalog = (OUTPUT / "stations.bin").read_bytes()
    crc = zlib.crc32(catalog[32:])
    (OUTPUT / f"stations-{crc:08x}.bin").write_bytes(catalog)
    shutil.copyfile(STAGED / "LICENSE", OUTPUT / "LICENSE")
    page = (BASE / "web" / "emu" / "index.html").read_text()
    worklet = (BASE / "web" / "emu" / "worklet.js").read_text()
    (OUTPUT / "index.html").write_text(integrate_page(page, VERSION))
    (OUTPUT / "worklet.js").write_text(integrate_worklet(worklet))

if __name__ == "__main__":
    build()
