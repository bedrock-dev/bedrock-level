param(
    [ValidateRange(1, 256)]
    [int]$Jobs = 18
)

$ErrorActionPreference = "Stop"
$source_dir = $PSScriptRoot
$build_dir = Join-Path $source_dir "build"

cmake -S $source_dir -B $build_dir -G "MinGW Makefiles" `
    -DCMAKE_C_COMPILER=gcc -DCMAKE_CXX_COMPILER=g++ `
    -DCMAKE_BUILD_TYPE=Release `
    -DBEDROCK_LEVEL_BUILD_APPS=ON `
    -DBEDROCK_LEVEL_BUILD_TESTS=ON `
    -DBEDROCK_LEVEL_BUILD_BENCHMARKS=ON
if ($LASTEXITCODE -ne 0) {
    throw "CMake configure failed ($LASTEXITCODE)."
}

cmake --build $build_dir --parallel $Jobs
if ($LASTEXITCODE -ne 0) {
    throw "Build failed ($LASTEXITCODE)."
}
