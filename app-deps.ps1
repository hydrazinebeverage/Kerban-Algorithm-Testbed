$ErrorActionPreference = 'Stop'
$base = Split-Path -Parent $PSScriptRoot
$v = Join-Path $base 'p2-vcpkg'
$env:Path = "$v\downloads\tools\cmake-4.4.5-windows\cmake-4.4.5-windows-x86_64\bin;D:\msys64\ucrt64\bin;$env:Path"
$env:VCPKG_MAX_CONCURRENCY = '6'
Push-Location -LiteralPath $base
try {
    & "$v\vcpkg.exe" install 'imgui[core,win32-binding,dx11-binding,docking-experimental]:x64-mingw-static' implot:x64-mingw-static toml11:x64-mingw-static --host-triplet=x64-mingw-static "--x-install-root=$base\app11-deps" "--x-buildtrees-root=$base\app11-trees" "--x-packages-root=$base\app11-packages" --disable-metrics
    if ($LASTEXITCODE) { throw 'App dependencies failed' }
    if (!(Test-Path 'D:\msys64\ucrt64\lib\libsqlite3.a')) { throw 'Missing UCRT64 SQLite development package' }
} finally { Pop-Location }
