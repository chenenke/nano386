#!/usr/bin/env bash
# Resilient build for arduino-cli 1.6.0 on this Windows box.
# 1.6.0 still has the random pipe deadlock on cc1plus children (observed:
# discovery runs 5 cc1plus -E workers in parallel; some hang at 0 CPU).
# Strategy: keep build flags CONSTANT (never touch build.options.json), run
# tools/build.sh repeatedly; detect a hung child via "same compiler PID set
# AND no new .o for STALL seconds", kill the whole process tree, retry.
# Each retry reuses already-produced .o files, so progress is monotonic.
# Once one discovery round survives, libraries.cache is written and later
# rounds skip the -E stage entirely.
set -u
export PATH="/d/hardware/tools/arduino-cli:$PATH"
cd "$(dirname "$0")/.." || exit 1
BUILD=build/postv3
LOG=build_16.log

count_objs() { find "$BUILD" -name "*.o" 2>/dev/null | wc -l; }

tool_pids() {
  ps -W 2>/dev/null | grep -E 'cc1plus|cc1\.exe|riscv32-esp-elf|collect2' | awk '{print $1}' | sort | tr '\n' ' '
}

kill_build_procs() {
  taskkill //F //IM cc1plus.exe //IM cc1.exe //IM riscv32-esp-elf-gcc.exe \
    //IM riscv32-esp-elf-g++.exe //IM riscv32-esp-elf-as.exe \
    //IM collect2.exe //IM arduino-cli.exe >/dev/null 2>&1 || true
  sleep 3
}

TICK=20          # seconds per sample
STALL_N=18       # 18 ticks = 6 min of frozen PID set + no .o growth -> deadlock
QUIET_N=15       # 15 ticks = 5 min with no compiler procs at all -> wedged parent
MAX_ATTEMPTS=30

for attempt in $(seq 1 $MAX_ATTEMPTS); do
  echo "=== attempt $attempt ($(date +%T)): $(count_objs) .o so far ==="
  kill_build_procs
  XIP=1 bash tools/build.sh </dev/null > "$LOG" 2>&1 &
  BPID=$!
  LAST=$(count_objs)
  LASTPIDS=$(tool_pids)
  STALL=0; QUIET=0; DONE=0; FAILED=0
  for tick in $(seq 1 400); do
    sleep $TICK
    if ! kill -0 $BPID 2>/dev/null; then
      wait $BPID; RC=$?
      if [ $RC -eq 0 ] && [ -s "$BUILD/nano_386.ino.elf" ]; then
        DONE=1
      elif grep -qiE "undefined reference|collect2.*error|fatal error:|Sketch too big|section.*exceeds|link.*failed" "$LOG" 2>/dev/null; then
        echo "BUILD FAILED (real compiler/linker error), stopping:"
        grep -iE "undefined reference|fatal error:|Sketch too big|exceeds|error:" "$LOG" | head -20
        FAILED=1
      else
        echo "build.sh exited rc=$RC without ELF (deadlock casualty); retrying"
      fi
      break
    fi
    if [ -s "$BUILD/nano_386.ino.elf" ] && ! kill -0 $BPID 2>/dev/null; then :; fi
    NOW=$(count_objs)
    PIDS=$(tool_pids)
    if [ "$NOW" -gt "$LAST" ] || [ "$PIDS" != "$LASTPIDS" ]; then
      LAST=$NOW; LASTPIDS="$PIDS"; STALL=0; QUIET=0; continue
    fi
    if [ -n "$PIDS" ]; then
      STALL=$((STALL+1))
      if [ $STALL -ge $STALL_N ]; then
        echo "deadlock: PID set [$PIDS] frozen ${STALL_N}x${TICK}s at $NOW .o; killing"
        kill_build_procs
        break
      fi
    else
      QUIET=$((QUIET+1))
      if [ $QUIET -ge $QUIET_N ]; then
        echo "wedged: no compiler procs for ${QUIET_N}x${TICK}s at $NOW .o; killing parent"
        kill_build_procs
        break
      fi
    fi
  done
  [ "$DONE" = 1 ] && { echo "BUILD_DONE elf: $(ls -la $BUILD/nano_386.ino.elf)"; exit 0; }
  [ "$FAILED" = 1 ] && exit 1
done
echo "GAVE UP after $MAX_ATTEMPTS attempts at $(count_objs) .o"
exit 1
