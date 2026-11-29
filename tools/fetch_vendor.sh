#!/usr/bin/env bash
# Fetch tiny386 at the pinned commit (vendor/tiny386.commit) into vendor/tiny386, the VGA BIOS from its release into
# vendor/vgabios.bin, and build vendor/bios.bin from the pinned SeaBIOS source with tiny386's seabios/patch as
# vendor/patches changes it (tools/build_seabios.sh: needs a gcc that builds 32-bit x86 code); both built into the
# firmware by tools/gen_bios.sh and checked against vendor/bios.lock (tools/check_bios.py). BIOS_FROM_SOURCE=1 builds
# the VGA BIOS from source too.
# Also ESP-Hosted's SDIO driver (vendor/esp-hosted.commit) into vendor/esp-hosted, see below.
set -euo pipefail
cd "$(dirname "$0")/../vendor"
COMMIT=$(cat tiny386.commit)
if [[ ! -d tiny386/.git ]]; then
  git clone https://github.com/hchunhui/tiny386 tiny386
fi
git -C tiny386 fetch --depth 1 origin "$COMMIT" 2>/dev/null || git -C tiny386 fetch origin
# (the files as tiny386 has them first: patches from an earlier run, or an earlier pin's, are taken out, and a
# patch that doesn't apply stops the script. Skipped, as it once was, the build went on without it.)
git -C tiny386 checkout -q -f "$COMMIT"
for p in patches/*.patch; do   # fixes of our own (see each patch)
  git -C tiny386 apply "../$p" || { echo "$p does not apply to tiny386 $COMMIT" >&2; exit 1; }
  echo "applied $p"
done
make -C tiny386 prepare HOSTCC=${HOSTCC:-cc}
if [[ "${BIOS_FROM_SOURCE:-0}" == 1 ]]; then
  ../tools/build_seabios.sh
else
  if [[ ! -f vgabios.bin ]]; then
    rm -rf tiny386-release && mkdir tiny386-release
    gh release download continuous -R hchunhui/tiny386 -p tiny386.tar.xz -D tiny386-release
    tar xJf tiny386-release/tiny386.tar.xz -C tiny386-release
    cp tiny386-release/tiny386/vgabios.bin .
  fi
  # (the release's bios.bin has tiny386's seabios/patch as it was: patch 0027 changes it, so it is built here)
  # (built again when it is neither the pinned image nor built here from the source as it is now: a checkout from
  # before patch 0027 kept the release's, of the same SeaBIOS version)
  python3 ../tools/check_bios.py --built bios.bin --only bios.bin . >/dev/null 2>&1 || BIOS_ONLY=1 ../tools/build_seabios.sh
  python3 ../tools/check_bios.py --built bios.bin .
fi
echo "tiny386 $COMMIT ready"

# Nano port (Route A): ESP-Hosted / C6 WiFi is NOT used. The on-board IP101
# Ethernet provides the web file manager through the sketch-local WiFi.h shim,
# and firmware/nano_386/src/esp_hosted_sdio.c is renamed .disabled. So no
# esp-hosted source download is needed here. (The original download block is
# kept in tools/fetch_vendor.sh.orig for reference if wireless is added later.)
echo "network: IP101 Ethernet via WiFi.h shim (no esp-hosted needed on Nano)"
