#!/usr/bin/env bash
# Resilient build wrapper for Windows: arduino-cli 1.2.2 intermittently
# deadlocks on a compiler child (the gcc/cc1plus child finishes in <1s when
# run by hand, but arduino-cli's pipe never closes). Signature of the deadlock:
# arduino-cli is alive but has NO cc1plus child and the .o count stops growing.
# Workaround: restart the incremental build; each restart reuses the .o files
# already produced, so progress is monotonic. A deadlock is detected after
# STALL_TICKS consecutive samples with no cc1plus child AND no new .o file.
set -u
export PATH="/d/hardware/tools/arduino-cli-1.2.2:$PATH"
cd "$(dirname "$0")/.." || exit 1
BUILD=build/postv3
LOG=build_xip0.log

count_objs() { find "$BUILD" -name "*.o" 2>/dev/null | wc -l; }
has_cc1plus() { ps -W 2>/dev/null | grep -qi "cc1plus" && echo 1 || echo 0; }
kill_build_procs() {
  taskkill //F //IM cc1plus.exe //IM riscv32-esp-elf-gcc.exe \
    //IM riscv32-esp-elf-g++.exe //IM arduino-cli.exe >/dev/null 2>&1 || true
  sleep 2
}

STALL_TICKS=12      # 12 samples x 10s = 2 min of "no compiler child, no new .o"
MAX_TICKS=240       # 40 min absolute cap per attempt
for attempt in $(seq 1 40); do
  echo "=== attempt $attempt ($(date +%T)): $(count_objs) .o so far ==="
  kill_build_procs
  # XIP=1 (build.sh default) is REQUIRED: xip_patch.py relocates the emulator
  # into PSRAM so text fits the 3 MB app partition. XIP=0 is 130% too big.
  XIP=1 bash tools/build.sh </dev/null > "$LOG" 2>&1 &
  BPID=$!
  LAST=$(count_objs)
  STALL=0
  DONE=0
  for tick in $(seq 1 $MAX_TICKS); do
    sleep 10
    if [ -f "$BUILD/nano_386.ino.elf" ] && [ -s "$BUILD/nano_386.ino.elf" ]; then
      wait $BPID; RC=$?
      if [ $RC -eq 0 ] && [ -f "$BUILD/nano_386.ino.elf" ]; then
        echo "BUILD_DONE elf=$(ls -la $BUILD/nano_386.ino.elf)"
        DONE=1
        break
      fi
    fi
    if ! kill -0 $BPID 2>/dev/null; then
      wait $BPID; RC=$?
      echo "build.sh exited rc=$RC"
      if grep -qiE "undefined reference|collect2\.exe: error|fatal error:|Sketch too big|text section exceeds" "$LOG" 2>/dev/null; then
        echo "BUILD FAILED (compiler/linker error):"
        grep -iE "undefined reference|collect2\.exe: error|fatal error:|error: |Sketch too big|exceeds" "$LOG" | head -25
        DONE=2
        break
      fi
      break
    fi
    NOW=$(count_objs)
    CC=$(has_cc1plus)
    if [ "$NOW" -gt "$LAST" ]; then LAST=$NOW; STALL=0; continue; fi
    if [ "$CC" = 1 ]; then STALL=0; continue; fi   # compiler busy on a big file
    STALL=$((STALL+1))
    if [ "$STALL" -ge "$STALL_TICKS" ]; then
      echo "deadlock: no new .o and no compiler child for 2 min at $NOW .o; retrying"
      break
    fi
  done
  if [ "$DONE" = 1 ]; then exit 0; fi
  if [ "$DONE" = 2 ]; then exit 1; fi
done
echo "GAVE UP after 40 attempts at $(count_objs) .o"
exit 1
