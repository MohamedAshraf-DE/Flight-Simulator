[CmdletBinding()]
param(
    [string]$GameDirectory,
    [string]$PortableZip,
    [string]$RedistDirectory,
    [string]$Compiler
)
$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent $PSScriptRoot
if ($PortableZip -and $GameDirectory) { throw 'Choose either GameDirectory or PortableZip.' }
if (-not $GameDirectory -and -not $PortableZip) {
    $GameDirectory = Join-Path $repo 'x64\Release'
}
$work = Join-Path ([System.IO.Path]::GetTempPath()) ('flight-setup-' + [guid]::NewGuid())
$payload = Join-Path $work 'payload'
New-Item -ItemType Directory -Path $payload -Force | Out-Null
try {
    if ($PortableZip) {
        $zip = (Resolve-Path $PortableZip).Path
        $expected = '17ce20e5e1ccfba310af519905f07f520ad5727ac1bd1d74d5e5c4d2eb767106'
        if ((Get-FileHash $zip -Algorithm SHA256).Hash.ToLowerInvariant() -ne $expected) {
            throw 'Portable ZIP does not match the verified v1.0.0 release.'
        }
        $unpacked = Join-Path $work 'unpacked'
        Expand-Archive -LiteralPath $zip -DestinationPath $unpacked
        $exe = @(Get-ChildItem -LiteralPath $unpacked -Recurse -File -Filter flightsim.exe)
        if ($exe.Count -ne 1) { throw 'Expected exactly one flightsim.exe in portable ZIP.' }
        $GameDirectory = $exe[0].Directory.FullName
    }
    $GameDirectory = (Resolve-Path $GameDirectory).Path
    $required = @('flightsim.exe','glew32.dll','SDL2.dll','SDL2_mixer.dll','ogg.dll','vorbis.dll','vorbisfile.dll','wavpackdll.dll')
    foreach ($file in $required) {
        $source = Join-Path $GameDirectory $file
        if (-not (Test-Path -LiteralPath $source -PathType Leaf)) { throw "Missing required file: $file" }
        Copy-Item -LiteralPath $source -Destination $payload
    }
    foreach ($directory in @('assets','shaders')) {
        $source = Join-Path $GameDirectory $directory
        if (-not (Test-Path -LiteralPath $source -PathType Container)) { throw "Missing required directory: $directory" }
        Copy-Item -LiteralPath $source -Destination $payload -Recurse
    }
    # Music is intentionally excluded; otherwise installed assets match the release.
    Get-ChildItem -LiteralPath $payload -Recurse -File -Filter '*.mp3' | Remove-Item -Force
    Copy-Item -LiteralPath (Join-Path $repo 'LICENSE') -Destination $payload
    foreach ($asset in @('assets\models\falcon.obj','shaders\ring.vert','shaders\sky.frag')) {
        if (-not (Test-Path -LiteralPath (Join-Path $payload $asset) -PathType Leaf)) { throw "Missing required asset: $asset" }
    }
    # App-local Microsoft Visual C++ runtime from the installed, licensed MSVC redistributable directory.
    if (-not $RedistDirectory) {
        $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
        if (-not (Test-Path $vswhere)) { throw 'Visual Studio is not installed; provide -RedistDirectory.' }
        $vs = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
        if (-not $vs) { throw 'MSVC not found.' }
        $dirs = @(
            Get-ChildItem (Join-Path $vs 'VC\Redist\MSVC') -Directory |
                Where-Object { $_.Name -match '^\d+\.\d+\.\d+$' } |
                Sort-Object { [version]$_.Name } -Descending |
                ForEach-Object { Get-ChildItem (Join-Path $_.FullName 'x64') -Directory -Filter 'Microsoft.VC*.CRT' -ErrorAction SilentlyContinue }
        )
        if (-not $dirs.Count) { throw 'No x64 Microsoft VC CRT redistributable directory found.' }
        $RedistDirectory = $dirs[0].FullName
    }
    foreach ($dll in @('msvcp140.dll','vcruntime140.dll','vcruntime140_1.dll')) {
        if (-not (Test-Path -LiteralPath (Join-Path $RedistDirectory $dll))) { throw "Missing redistributable runtime: $dll" }
    }
    Copy-Item (Join-Path $RedistDirectory '*.dll') -Destination $payload
    if (-not $Compiler) {
        $Compiler = @(
            (Join-Path ${env:ProgramFiles(x86)} 'Inno Setup 6\ISCC.exe'),
            (Join-Path $env:ProgramFiles 'Inno Setup 6\ISCC.exe'),
            (Join-Path $env:LOCALAPPDATA 'Programs\Inno Setup 6\ISCC.exe'),
            (Join-Path $env:ProgramFiles 'Inno Setup 7\ISCC.exe')
        ) | Where-Object { Test-Path -LiteralPath $_ } | Select-Object -First 1
        if (-not $Compiler) { $Compiler = (Get-Command ISCC.exe -ErrorAction SilentlyContinue).Source }
    }
    if (-not $Compiler) { throw 'Inno Setup compiler not found. Install Inno Setup or use -Compiler.' }
    & $Compiler "/DPayloadDir=$payload" (Join-Path $PSScriptRoot 'FlightSimulator.iss')
    if ($LASTEXITCODE -ne 0) { throw "Inno Setup failed: $LASTEXITCODE" }
    $result = Join-Path $repo 'dist\Flight-Simulator-v1.0.0-Windows-x64-Setup.exe'
    if (-not (Test-Path -LiteralPath $result -PathType Leaf)) { throw 'Setup executable missing.' }
    Get-Item -LiteralPath $result
    Get-FileHash -LiteralPath $result -Algorithm SHA256
} finally {
    Remove-Item -LiteralPath $work -Recurse -Force -ErrorAction SilentlyContinue
}
