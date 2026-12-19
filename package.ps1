param([string]$Name)
if (!$Name) {
    $version = (Get-Content -Raw -LiteralPath "$PSScriptRoot\vcpkg.json" | ConvertFrom-Json).'version-string'
    $Name = "Kerban-Algorithm-Testbed-$version-win64"
}
$ErrorActionPreference = 'Stop'
if ($Name -notmatch '^[a-zA-Z0-9][a-zA-Z0-9_.-]+$') {throw 'Use a simple new folder name'}
$base = Split-Path -Parent $PSScriptRoot
$release = Join-Path $PSScriptRoot 'build\release'
$app = Join-Path $base $Name
$ucrt = 'D:\msys64\ucrt64'
if ((Test-Path -LiteralPath $app) -or (Test-Path -LiteralPath "$app.zip")) { throw 'Choose a new -Name to preserve existing releases and experiments.' }
New-Item -ItemType Directory -Path $app,"$app\scripts","$app\licenses" | Out-Null
Copy-Item -LiteralPath "$release\KSPController.exe","$release\ksp_controller.exe","$PSScriptRoot\USER_GUIDE.md","$PSScriptRoot\SDK.md","$PSScriptRoot\FLIGHT.md","$PSScriptRoot\flowchart.png","$PSScriptRoot\data_management.png" -Destination $app
Copy-Item -LiteralPath "$PSScriptRoot\sdk" -Destination $app -Recurse
foreach ($namePart in 'observe','ascent','hold_speed','throttle','sounding','hover','orbit') {
    Copy-Item -LiteralPath "$release\scripts\$namePart.exe","$PSScriptRoot\scripts\$namePart.cpp" -Destination "$app\scripts"
}
Copy-Item -LiteralPath "$PSScriptRoot\scripts\direct_read.cpp" -Destination "$app\scripts"
foreach ($lib in 'libgcc_s_seh-1.dll','libstdc++-6.dll','libwinpthread-1.dll') {
    Copy-Item -LiteralPath "$ucrt\bin\$lib" -Destination $app
}
foreach ($lib in 'krpc','asio','abseil','protobuf','utf8-range','imgui','implot','toml11') {
    $tree = if ($lib -in 'imgui','implot','toml11') { 'app11-deps' } else { 'p2-vcpkg\installed' }
    Copy-Item -LiteralPath "$base\$tree\x64-mingw-static\share\$lib\copyright" -Destination "$app\licenses\$lib.txt"
}
foreach ($license in 'sqlite3','gcc-libs','libwinpthread','winpthreads') {
    Copy-Item -LiteralPath "$ucrt\share\licenses\$license" -Destination "$app\licenses" -Recurse
}
Compress-Archive -LiteralPath $app -DestinationPath "$app.zip"
$hash = (Get-FileHash -LiteralPath "$app.zip").Hash
"$hash  $Name.zip" | Set-Content -Encoding ascii -LiteralPath "$app.zip.sha256"
Get-Item -LiteralPath "$app.zip" | Format-List FullName,Length
$hash
