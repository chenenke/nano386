# Build the W700 7-inch panel variant in its own build directory.
# Run from PowerShell (or "powershell -NoProfile -File build_w700.ps1").
$env:MSYSTEM = $null   # IDF rejects MSys/Mingw env leaked from Git Bash
$env:IDF_TOOLS_PATH="C:\Espressif\tools"
$env:IDF_PYTHON_ENV_PATH="C:\Espressif\tools\python\v6.1.1\venv"
$env:IDF_PATH="C:\esp\v6.1.1\esp-idf"
$env:ESP_IDF_VERSION="6.1"
$env:IDF_CCACHE_ENABLE="1"
$env:PATH="C:\Espressif\tools\ccache\4.12.1\;C:\Espressif\tools\cmake\4.0.3\bin;C:\Espressif\tools\ninja\1.12.1\;C:\Espressif\tools\riscv32-esp-elf\esp-15.2.0_20251204\riscv32-esp-elf\bin;C:\Espressif\tools\python\v6.1.1\venv\Scripts;C:\Espressif\tools\idf-exe\1.0.3\;$env:PATH"

$root = "D:\hardware\esp32p4nano\B_w700_7c"
$build = "$root\build_nano_w700"
if (-not (Test-Path "$build\CMakeCache.txt")) {
  & cmake.exe -S $root -B $build -G Ninja `
    "-DCMAKE_TOOLCHAIN_FILE=C:/esp/v6.1.1/esp-idf/tools/cmake/toolchain-esp32p4.cmake" `
    -DIDF_TARGET=esp32p4 -DESP386_TARGET=nano_w700
  if ($LASTEXITCODE -ne 0) { exit 1 }
}
Push-Location $build
& ninja -j 8
$code = $LASTEXITCODE
Pop-Location
exit $code
