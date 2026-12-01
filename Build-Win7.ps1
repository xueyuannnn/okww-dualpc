param(
    [Parameter(Mandatory=$true)][string]$QtRoot,
    [string]$OpenCvRoot = '',
    [string]$BuildDirectory = '',
    [string]$Version = '',
    [switch]$Test
)
$ErrorActionPreference = 'Stop'
$projectRoot = $PSScriptRoot
if (!$OpenCvRoot) { $OpenCvRoot = Join-Path $projectRoot 'native/deps/win7/opencv5/opencv/build' }
if (!$BuildDirectory) { $BuildDirectory = Join-Path $projectRoot 'build/win7-x64' }
$releaseVersion=(Get-Content -LiteralPath (Join-Path $projectRoot 'native/RELEASE_VERSION') -Raw).Trim()
$releaseTag='v'+$releaseVersion
$releaseCommit=& git -C $projectRoot rev-parse ($releaseTag+'^{commit}')
if ($LASTEXITCODE) { throw 'Start from the published application Release checkout, not a development version.' }
$headCommit=& git -C $projectRoot rev-parse HEAD
if ($LASTEXITCODE -or $releaseCommit -ne $headCommit) { throw 'The Win7 source HEAD must match the selected Release tag.' }
if (!$Version) { $Version=$releaseVersion+'-win7-test.1' }
if (!$Version.StartsWith($releaseVersion+'-win7-test.')) { throw 'Win7 version must match its application Release baseline.' }
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio/Installer/vswhere.exe'
$vs = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (!$vs) { throw 'Visual Studio C++ tools are required.' }
$cmake = Join-Path $vs 'Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe'
$env:CARGO_HOME = Join-Path $projectRoot '.rust-tools/cargo'
$env:RUSTUP_HOME = Join-Path $projectRoot '.rust-tools/rustup'
$rustup = Join-Path $env:CARGO_HOME 'bin/rustup.exe'
& $rustup component add rust-src --toolchain 1.100.0
if ($LASTEXITCODE) { throw 'The pinned rust-src component is required to build Win7 std.' }
& $cmake -S (Join-Path $projectRoot 'native') -B $BuildDirectory -G 'Visual Studio 17 2022' -A x64 `
    "-DCMAKE_PREFIX_PATH=$QtRoot" "-DOpenCV_DIR=$OpenCvRoot" '-DOKWW_WINDOWS7=ON' `
    "-DOKWW_RELEASE_VERSION_OVERRIDE=$Version" '-DOKWW_FULL_NATIVE=ON' '-DOKWW_BUILD_COMPAT=OFF'
if ($LASTEXITCODE) { throw 'Win7 CMake configure failed.' }
$targets = @('OKWWNativeDev','native_runtime_check','native_tests','runtime_tests','workshop_tests','win7_loader_probe')
& $cmake --build $BuildDirectory --config Release --parallel 4 --target @targets
if ($LASTEXITCODE) { throw 'Win7 build failed.' }
if ($Test) {
    $ctest = Join-Path (Split-Path $cmake -Parent) 'ctest.exe'
    $previousPath=$env:PATH
    $previousPlugins=$env:QT_PLUGIN_PATH
    try {
        $env:PATH="$(Join-Path $projectRoot 'native/deps/win7/qt6.8.5');$OpenCvRoot/x64/vc16/bin;$previousPath"
        $env:QT_PLUGIN_PATH=Join-Path $projectRoot 'native/deps/win7/qt6.8.5'
        & $ctest --test-dir $BuildDirectory -C Release -R '^(native_tests|runtime_tests|rust_core_tests)$' --output-on-failure
        if ($LASTEXITCODE) { throw 'Win7 target tests failed on this host; this does not certify Win7 execution.' }
    } finally {
        $env:PATH=$previousPath
        $env:QT_PLUGIN_PATH=$previousPlugins
    }
}
Write-Output (Join-Path $BuildDirectory 'Release/OKWW-DualPC-Win7-x64-Test.exe')
