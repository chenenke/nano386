# COM11 (osptek_c5, C5 copro) build in B\build. MSYSTEM leaks from Git Bash.
Remove-Item Env:MSYSTEM -ErrorAction SilentlyContinue
$env:IDF_TOOLS_PATH="C:\Espressif\tools"
$env:IDF_PYTHON_ENV_PATH="C:\Espressif\tools\python\v6.1.1\venv"
$env:IDF_PATH="C:\esp\v6.1.1\esp-idf"
$env:ESP_IDF_VERSION="6.1"
$env:IDF_CCACHE_ENABLE="1"
$env:PATH="C:\Espressif\tools\ccache\4.12.1\;C:\Espressif\tools\cmake\4.0.3\bin;C:\Espressif\tools\ninja\1.12.1\;C:\Espressif\tools\riscv32-esp-elf\esp-15.2.0_20251204\riscv32-esp-elf\bin;C:\Espressif\tools\python\v6.1.1\venv\Scripts;C:\Espressif\tools\idf-exe\1.0.3\;$env:PATH"

# Reuse the existing build dir (ESP386_TARGET=osptek_c5 already cached).
# CMakeLists.txt regenerates sdkconfig from defaults + coproc_c5 on reconfigure.
Set-Location D:\hardware\esp32p4nano\B\build
& ninja -j 4
exit $LASTEXITCODE
