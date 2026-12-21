# Compile the real form and selection code into the test executable. No game starts.
param(
    [string]$Steam = (Join-Path $env:TEMP 'PzreEmptyLibrary'),
    [string]$Workshop,
    [string]$Local
)
$ErrorActionPreference = 'Stop'
$repository = Split-Path -Parent $PSScriptRoot
$work = Join-Path $repository ('.work\order-tests-' + [guid]::NewGuid().ToString('N'))
New-Item -Path $work -ItemType Directory | Out-Null
$framework = Join-Path $env:windir 'Microsoft.NET\Framework64\v4.0.30319'
$references = @('System.Drawing.dll', 'System.Windows.Forms.dll', 'System.IO.Compression.dll',
    'System.IO.Compression.FileSystem.dll', 'System.Web.Extensions.dll', 'System.Numerics.dll', 'System.Numerics.Vectors.dll') |
    ForEach-Object { '/reference:' + (Join-Path $framework $_) }
$sources = (Get-ChildItem -LiteralPath (Join-Path $repository 'src') -Filter '*.cs' -File).FullName
$exe = Join-Path $work 'LauncherOrder.exe'
& (Join-Path $framework 'csc.exe') /nologo /target:exe /platform:x64 /optimize+ /warnaserror+ /main:PzreWorkshopBridge.LauncherOrder ("/out:$exe") $references $sources (Join-Path $PSScriptRoot 'LauncherOrder.cs')
if ($LASTEXITCODE) { throw 'Launcher order test did not compile.' }
$params = @((Join-Path $work 'mods'), $Steam)
if ($Workshop) {
    $params += $Workshop
    if ($Local) { $params += $Local }
}
& $exe @params
if ($LASTEXITCODE) { throw 'Launcher order checks failed.' }
# Keep failed runs for inspection. Successful fixtures contain only generated test data.
$fixture = Get-Item -LiteralPath $work
if ($fixture.Parent.FullName -eq (Join-Path $repository '.work') -and
    $fixture.Name -match '^order-tests-[0-9a-f]{32}$' -and
    !($fixture.Attributes -band [IO.FileAttributes]::ReparsePoint) -and
    !(Get-ChildItem -LiteralPath $fixture.FullName -Recurse -Force -Attributes ReparsePoint)) {
    Remove-Item -LiteralPath $fixture.FullName -Recurse -Force
}
