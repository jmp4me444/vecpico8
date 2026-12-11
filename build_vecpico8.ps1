$ErrorActionPreference = "Stop"

$env:PATH = "C:\Program Files\CMake\bin;c:\Users\jmp4m\OneDrive\Desktop\VECTREX\tools\ninja;c:\Users\jmp4m\OneDrive\Desktop\VECTREX\tools\bin;C:\WINDOWS\.cargo\bin;" + $env:PATH
$env:UVM2_HEAP = "32768"

$kit   = "C:/Users/jmp4m/OneDrive/Desktop/VECTREX/uvmc2-starter-kit"
$tools = "C:/Users/jmp4m/OneDrive/Desktop/VECTREX/tools"
$proj  = "C:/Users/jmp4m/OneDrive/Desktop/VECTREX/vecpico8"
$f8    = "$proj/fake-08"
$bld   = "$proj/build_uvm2/pico"

$z8wrap = "$proj/build_uvm2/z8lua_cxx"
New-Item -ItemType Directory -Force -Path $z8wrap | Out-Null
$z8lua = @(
    "lapi.c","lauxlib.c","lbaselib.c","lbitlib.c","lcode.c",
    "lcorolib.c","lctype.c","ldblib.c","ldebug.c","ldo.c","ldump.c",
    "lfunc.c","lgc.c","linit.c","liolib.c","llex.c","lmem.c",
    "loadlib.c","lobject.c","lopcodes.c","loslib.c","lparser.c",
    "lpico8lib.c","lstate.c","lstring.c","lstrlib.c","ltable.c",
    "ltablib.c","ltm.c","lundump.c","lvm.c","lzio.c"
) | ForEach-Object {
    $cpp = "$z8wrap/$($_).cpp"
    $want = "#define LUA_USE_LONGJMP 1`n#include `"$f8/libs/z8lua/$_`""
    if (-not (Test-Path $cpp) -or (Get-Content -Raw $cpp) -ne $want) {
        Set-Content -Path $cpp -Value $want -NoNewline
    }
    $cpp
}

$f8cxx = @(
    "Input.cpp","cart.cpp","emojiconversion.cpp",
    "fontdata.cpp","graphics.cpp","mathhelpers.cpp",
    "nibblehelpers.cpp","picoluaapi.cpp","printHelper.cpp",
    "stringToDataHelpers.cpp","vm.cpp"
) | ForEach-Object { "$f8/source/$_" }

$srcs = @(
    "$proj/src/main.cpp",
    "$proj/src/uvmc2_host.cpp",
    "$proj/src/uvmc2_filehelpers.cpp",
    "$proj/src/uvmc2_audio_stub.cpp",
    "$proj/src/uvmc2_lodepng_stub.cpp",
    "$kit/sdk/vpy-c/vpy.c",
    "$kit/sdk/rp2350-sdk/sdk_rp2350.c"
) + $z8lua + $f8cxx

$incs = @(
    "$proj/src",
    "$f8/source",
    "$f8/libs/z8lua",
    "$f8/libs/lodepng",
    "$kit/sdk/vpy-c/include",
    "$kit/sdk/pitrex-sim/include",
    "$kit/sdk/uvm2-sdk"
)

$defs = @(
    "VPY_RP2350",
    "UVM2_HZ=50",
    "UVM2_SUBUNITS",
    "UVM2_DUAL_CORE",
    "UVM2_PIO_STREAM=1",
    "UVM2_CMD_CAPACITY=3072",
    "VPY_SB_MAX=512",
    "PICO_MALLOC_PANIC=0",
    "UVM2_NO_INTRO",
    "LUA_USE_LONGJMP",
    "LODEPNG_NO_COMPILE_ENCODER",
    "LODEPNG_NO_COMPILE_DISK",
    "LODEPNG_NO_COMPILE_ANCILLARY_CHUNKS",
    "LODEPNG_NO_COMPILE_ERROR_TEXT",
    "LODEPNG_NO_COMPILE_CPP"
)

$opts = @(
    "-Os",
    "-Wno-double-promotion",
    "-Wno-unused-variable",
    "-Wno-unused-function",
    "-Wno-sign-compare"
)

cmake -G Ninja -S "$kit/sdk/uvm2-sdk/pico" -B "$bld" `
  -DCMAKE_BUILD_TYPE=MinSizeRel `
  -DCMAKE_TOOLCHAIN_FILE="$kit/third_party/pico-sdk/cmake/preload/toolchains/pico_arm_cortex_m33_gcc.cmake" `
  -DPICO_SDK_PATH="$kit/third_party/pico-sdk" `
  -DPICO_TOOLCHAIN_PATH="$tools" `
  -Dpicotool_DIR="$tools/picotool/picotool" `
  -Dpioasm_DIR="$tools/pico-sdk-tools/pioasm" `
  -DUVM2_SDK_DIR="$kit/sdk/uvm2-sdk" `
  -DUVM2_NAME=vecpico8 `
  -DUVM2_GAME_SRCS="$($srcs -join ';')" `
  -DUVM2_GAME_INCS="$($incs -join ';')" `
  -DUVM2_GAME_DEFS="$($defs -join ';')" `
  -DUVM2_GAME_OPTS="$($opts -join ';')" `
  -DUVM2_GAME_LIBS="m"

if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

cmake --build "$bld" -j8
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

& "$tools/bin/arm-none-eabi-size.exe" "$bld/vecpico8.elf"
Copy-Item "$bld/vecpico8.um2" "$proj/vecpico8.um2" -Force
Get-Item "$proj/vecpico8.um2" | Select-Object FullName, Length
