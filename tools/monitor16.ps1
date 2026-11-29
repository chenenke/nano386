# Autonomous build monitor for arduino-cli 1.6.0 pipe-deadlock workaround.
# Launches tools/build.sh (XIP=1, unchanged flags), watches compiler child
# processes. Deadlock signature: compiler PID set frozen AND .o count frozen
# AND total compiler CPU frozen for STALL_TICKS x TICK seconds -> kill the
# whole build chain and relaunch. Existing .o files are reused, so progress
# is monotonic. Success: nano_386.ino.elf appears and bash exits 0.
# Real compiler/linker errors in the log abort immediately (no retry).
$ErrorActionPreference = 'Continue'
$root  = 'D:\hardware\esp32p4nano\A'
$build = Join-Path $root 'build\postv3'
$elf   = Join-Path $build 'nano_386.ino.elf'
$log   = Join-Path $root 'build_full.log'
$mon   = Join-Path $root 'monitor16.log'
$bashExe = 'C:\Users\chenenke\AppData\Local\Programs\WorkBuddy\resources\vendor\PortableGit\usr\bin\bash.exe'

function Log($msg) {
  $line = "{0} {1}" -f (Get-Date -Format 'HH:mm:ss'), $msg
  $line | Tee-Object -FilePath $mon -Append
}
function CountObjs {
  (Get-ChildItem $build -Recurse -Filter *.o -ErrorAction SilentlyContinue).Count
}
function CompilerProcs {
  Get-Process cc1plus,cc1,riscv32-esp-elf-gcc,riscv32-esp-elf-g++,riscv32-esp-elf-as,riscv32-esp-elf-ld,collect2 -ErrorAction SilentlyContinue
}
function KillBuild {
  foreach ($n in 'cc1plus','cc1','riscv32-esp-elf-gcc','riscv32-esp-elf-g++','riscv32-esp-elf-as','riscv32-esp-elf-ld','collect2','arduino-cli','riscv32-esp-elf-ar') {
    Get-Process $n -ErrorAction SilentlyContinue | Stop-Process -Force -Confirm:$false
  }
  Start-Sleep -Seconds 3
}

$TICK = 20        # seconds per poll
$STALL_TICKS = 12 # 12 x 20s = 4 min frozen -> deadlock
$MAX_ATTEMPTS = 60

for ($attempt = 1; $attempt -le $MAX_ATTEMPTS; $attempt++) {
  $objs = CountObjs
  Log ("=== attempt $attempt : $objs .o ===")
  KillBuild
  $bcmd = 'cd /d/hardware/esp32p4nano/A && export PATH=/d/hardware/tools/arduino-cli:/c/Users/chenenke/.workbuddy/binaries/python/versions/3.13.12:$PATH && XIP=1 bash tools/build.sh > build_full.log 2>&1'
  $bp = Start-Process -FilePath $bashExe -ArgumentList '-c', ('"' + $bcmd + '"') -WindowStyle Hidden -PassThru
  $lastObjs = CountObjs
  $lastSig = ''
  $lastCpu = 0.0
  $stall = 0
  $outcome = ''
  for ($tick = 1; $tick -le 450; $tick++) {
    Start-Sleep -Seconds $TICK
    if ($bp.HasExited) {
      if ((Test-Path $elf) -and ((Get-Item $elf).Length -gt 1MB)) { $outcome = 'DONE' }
      elseif (Select-String -Path $log -Pattern 'undefined reference|fatal error|Sketch too big|section.*exceed|collect2.*error' -Quiet -ErrorAction SilentlyContinue) { $outcome = 'FAILED_REAL' }
      else { $outcome = 'RETRY' }
      if ($outcome -eq 'RETRY') {
        Get-Content $log -Tail 4 -ErrorAction SilentlyContinue | ForEach-Object { Log ("  log: " + $_) }
      }
      break
    }
    if ((Test-Path $elf) -and ((Get-Item $elf).Length -gt 1MB) -and $bp.HasExited) { $outcome = 'DONE'; break }
    $objs = CountObjs
    $cps = CompilerProcs
    $cpu = 0.0; $pids = ''
    foreach ($p in $cps) { $cpu += $p.CPU; $pids += "$($p.Id) " }
    if (($objs -ne $lastObjs) -or ($pids -ne $lastSig) -or ([Math]::Abs($cpu - $lastCpu) -gt 0.01)) {
      $lastObjs = $objs; $lastSig = $pids; $lastCpu = $cpu; $stall = 0
      continue
    }
    $stall++
    if ($stall -ge $STALL_TICKS) {
      Log ("deadlock: procs[$pids] frozen $($STALL_TICKS * $TICK)s at $objs .o; killing")
      KillBuild
      Stop-Process -Id $bp.Id -Force -ErrorAction SilentlyContinue -Confirm:$false
      $outcome = 'DEADLOCK'
      break
    }
  }
  if ($outcome -eq '') { $outcome = 'TIMEOUT' ; KillBuild ; Stop-Process -Id $bp.Id -Force -ErrorAction SilentlyContinue -Confirm:$false }
  Log ("attempt $attempt outcome=$outcome objs=$(CountObjs)")
  if ($outcome -eq 'DONE')   { Log "BUILD_DONE"; exit 0 }
  if ($outcome -eq 'FAILED_REAL') {
    Log "BUILD FAILED with real error:"
    Select-String -Path $log -Pattern 'undefined reference|fatal error|Sketch too big|exceed|error' | Select-Object -First 15 | ForEach-Object { Log ("  " + $_.Line) }
    exit 1
  }
  if ($outcome -eq 'TIMEOUT') { Log 'tick budget exhausted; retrying' }
}
Log "GAVE_UP at $(CountObjs) .o"
exit 1
