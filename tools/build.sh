#!/usr/bin/env bash
# Build (and optionally flash) the Nano PC firmware:  tools/build.sh [upload [PORT]]
#
#   CHIP=postv3 tools/build.sh                 build for P4 rev >= v3.0 (the Nano; default here)
#   CHIP=postv3 tools/build.sh upload COM4     build and flash to COM4
#
# Route A: the tab5-pc Arduino application is kept intact; sketch-local
# M5Unified.h / WiFi.h shims map it onto the Waveshare ESP32-P4-NANO
# (JD9366 800x1280 DSI, GT911/TDDI touch, IP101 Ethernet web, ES8311 audio).
#
# Differences from upstream tools/build.sh:
#   * FQBN is the generic esp32:esp32:esp32p4 board, not m5stack:m5stack_tab5
#   * esp-hosted is NOT compiled in -- networking is the on-board Ethernet
#   * sketch/build artifact names are nano_386 instead of tab5_386
set -euo pipefail
if [[ $# -gt 2 || ( $# -gt 0 && "$1" != "upload" ) ]]; then
  echo "Usage: [CHIP=postv3|prev3] [XIP=1|0] $0 [upload [PORT]]" >&2
  exit 2
fi
cd "$(dirname "$0")/.."
# Windows gcc needs drive-letter paths, not Git-Bash's /d/... form.
ROOT=$(pwd -W 2>/dev/null || pwd)
CHIP=${CHIP:-postv3}                 # Nano silicon is rev v3.x: postv3 is mandatory
[[ "$CHIP" == prev3 || "$CHIP" == postv3 ]] || { echo "CHIP must be prev3 or postv3" >&2; exit 2; }
PORT=${2:-/dev/ttyACM0}

# Generic ESP32-P4 board, 16 MB flash, PSRAM, postv3. huge_app gives the
# largest stock factory partition; the emulator itself runs from PSRAM through
# tools/xip.ld + xip_patch.py.
FQBN="esp32:esp32:esp32p4:ChipVariant=$CHIP,PSRAM=enabled,FlashSize=16M,PartitionScheme=huge_app,UploadMode=default"
SKETCH="$ROOT/firmware/nano_386"
BUILD="$ROOT/build/$CHIP"

# NANO_DYNAMIC_FMOPL: AdLib tables are allocated at runtime instead of the
# pre-generated fmopl.inc (which needs a host gcc -m32 to build). See the
# nano-9999-dynamic-fmopl.patch in vendor/patches.
ADATA=$(arduino-cli config get directories.data 2>/dev/null || echo "$HOME/.arduino15")
AUSER=$(arduino-cli config get directories.user 2>/dev/null || echo "$HOME/Arduino")
# Panel_JD9366.h uses <lgfx/v1/platforms/esp32p4/Panel_DSI.hpp>; the Arduino
# library src root must be on the include path for sketch-local headers.
M5GFX_SRC=$(find "$AUSER/libraries/M5GFX" -maxdepth 2 -type d -name src 2>/dev/null | head -1)
M5GFX_LIB_OPT=()
if [[ -n "$M5GFX_SRC" ]]; then
  # convert /c/... -> C:/... for the Windows compiler
  # IMPORTANT: do NOT add -I$M5GFX_SRC here. If M5GFX.h resolves via -I during
  # arduino-cli's library discovery, the M5GFX library is never registered and
  # every lgfx symbol goes undefined at link time. The .ino includes M5GFX.h
  # (directly and via the M5Unified.h shim), so normal discovery finds the real
  # library and compiles all of its implementation files.
  M5GFX_INC=""
else
  M5GFX_INC=""
fi
# The sketch dir is already on Arduino's include path; only tiny386/M5GFX-src need adding.
FLAGS="-I$ROOT/vendor/tiny386 -DLV_CONF_INCLUDE_SIMPLE -DNANO_DYNAMIC_FMOPL $M5GFX_INC ${DEFS:-}"
FLAGS="$FLAGS -ffile-prefix-map=$ROOT=nano-pc -ffile-prefix-map=$AUSER=Arduino -ffile-prefix-map=$ADATA=arduino15"

for lib in M5GFX lvgl; do
  arduino-cli lib list 2>/dev/null | grep -qi "$lib" || \
    echo "NOTE: library '$lib' not reported installed; see A/README.md setup steps" >&2
done

# With NANO_DYNAMIC_FMOPL the static fmopl.inc is not needed (no host gcc/make).

# BIOS images are built into the firmware (SeaBIOS + VGA BIOS), fetched/built by
# tools/fetch_vendor.sh. Reuse upstream's verified images if present.
B="$SKETCH/src/bios_rom.c"
[[ -f "$B" && "$B" -nt "$ROOT/vendor/bios.bin" && "$B" -nt "$ROOT/vendor/vgabios.bin" ]] || \
  { echo "BIOS images missing; run tools/fetch_vendor.sh first" >&2; exit 1; }

# XIP: link the emulator to run from PSRAM, then move its bytes into the image.
XIPP=()
if [[ "${XIP:-1}" != 0 ]]; then
  XIPP=(--build-property "recipe.hooks.linking.prelink.1.pattern=python3 $ROOT/tools/xip_patch.py ld {compiler.sdk.path}/ld/sections.ld {build.path}.ld/sections.ld"
        --build-property "recipe.hooks.linking.postlink.1.pattern=python3 $ROOT/tools/xip_patch.py {build.path}/{build.project_name}.elf")
  mkdir -p "$BUILD.ld"
  # The link resolves "sections.ld" from its working directory before the
  # core's own copy (ld searches -T scripts in the CWD first), so run the
  # compile with cwd = $BUILD.ld holding the prelink-patched script --
  # upstream tab5-pc does exactly this; without it no .t386_xip section
  # ends up in the ELF and the sketch is 130% of the app partition.
  cd "$BUILD.ld"
else
  rm -rf "$BUILD.ld"
fi

DISC=()
if [[ "${DISCOVER:-0}" == 1 ]]; then
  # Library-discovery-only pass: single-threaded (-E scans are pipe-volume
  # sensitive; parallel scans trigger the arduino-cli Windows pipe deadlock).
  # Writes libraries.cache + includes.cache so a later full build skips -E.
  DISC=(--only-compilation-database --jobs 1)
fi
arduino-cli compile --fqbn "$FQBN" --build-path "$BUILD" \
  --build-property "compiler.c.extra_flags=$FLAGS" \
  --build-property "compiler.cpp.extra_flags=$FLAGS" "${XIPP[@]}" "${DISC[@]}" "$SKETCH"
cd "$ROOT"
if [[ "${DISCOVER:-0}" == 1 ]]; then
  [[ -f "$BUILD/libraries.cache" && -f "$BUILD/includes.cache" ]] && \
    echo "DISCOVERY_OK: libraries.cache + includes.cache written" || \
    { echo "DISCOVERY_INCOMPLETE: caches missing" >&2; exit 1; }
  exit 0
fi
[[ -f "$BUILD/nano_386.ino.full.elf" && "${XIP:-1}" != 0 ]] || \
  cp "$BUILD/nano_386.ino.elf" "$BUILD/nano_386.ino.full.elf"

# tp register check: translated code keeps a host address in tp; nothing else
# in the firmware may read it (upstream tools/tp_check.py).
OBJDUMP=$(ls "$ADATA"/packages/esp32/tools/esp-rv32/*/bin/riscv32-esp-elf-objdump 2>/dev/null | tail -1 || true)
if [[ -n "$OBJDUMP" ]]; then
  python3 "$ROOT/tools/tp_check.py" "$OBJDUMP" "$BUILD/nano_386.ino.full.elf"
else
  echo "no objdump found: the firmware's uses of tp were not checked" >&2
fi

if [[ "${1:-}" == "upload" ]]; then
  arduino-cli upload --fqbn "$FQBN" --port "$PORT" --input-dir "$BUILD"
fi
