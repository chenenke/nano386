# p4wifi6kit build in its own build dir (PowerShell env per HANDOVER §3).
# Started from Git Bash, MSYSTEM leaks into children and IDF's python check
# rejects it ("MSys/Mingw is not supported") -- strip it first.
Remove-Item Env:MSYSTEM -ErrorAction SilentlyContinue
$env:IDF_TOOLS_PATH="C:\Espressif\tools"
# idf_tools.py expects tools\python_env\idf6.1_py3.11_env (not created by this
# machine's installer layout); point it at the venv the handover PATH uses.
$env:IDF_PYTHON_ENV_PATH="C:\Espressif\tools\python\v6.1.1\venv"
$env:IDF_PATH="C:\esp\v6.1.1\esp-idf"
$env:ESP_IDF_VERSION="6.1"
$env:IDF_CCACHE_ENABLE="1"
$env:PATH="C:\Espressif\tools\ccache\4.12.1\;C:\Espressif\tools\cmake\4.0.3\bin;C:\Espressif\tools\ninja\1.12.1\;C:\Espressif\tools\riscv32-esp-elf\esp-15.2.0_20251204\riscv32-esp-elf\bin;C:\Espressif\tools\python\v6.1.1\venv\Scripts;C:\Espressif\tools\idf-exe\1.0.3\;$env:PATH"

# Co-processor (C5/C6) is derived from -DESP386_TARGET by CMakeLists.txt; no
# hand-written -DSDKCONFIG needed -- Kconfig generates the sdkconfig in the
# build dir from sdkconfig.defaults + sdkconfig.defaults.coproc_<c5|c6>.
if (-not (Test-Path "D:\hardware\esp32p4nano\B\build_p4wifi6kit\CMakeCache.txt")) {
  & cmake.exe -S D:\hardware\esp32p4nano\B -B D:\hardware\esp32p4nano\B\build_p4wifi6kit -G Ninja `
    "-DCMAKE_TOOLCHAIN_FILE=C:/esp/v6.1.1/esp-idf/tools/cmake/toolchain-esp32p4.cmake" `
    -DIDF_TARGET=esp32p4 -DESP386_TARGET=p4wifi6kit
  if ($LASTEXITCODE -ne 0) { exit 1 }
}
Set-Location D:\hardware\esp32p4nano\B\build_p4wifi6kit
& ninja -j 4
exit $LASTEXITCODE
