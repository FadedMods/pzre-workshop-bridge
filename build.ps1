param([string]$JavaHome, [string]$CMakePath, [string]$FjlAgentJar, [string]$OutputPath, [string]$StockGameJar,
    [string]$SourceLinkedWorkshop, [switch]$CleanNative, [switch]$WithOfflineTranslation)

$ErrorActionPreference = 'Stop'
$linkedReceipt = $null
if ($SourceLinkedWorkshop) {
    $SourceLinkedWorkshop = (Resolve-Path -LiteralPath $SourceLinkedWorkshop).ProviderPath
    $receiptPath = [IO.Path]::ChangeExtension($SourceLinkedWorkshop, '.build.json')
    $linkedReceipt = Get-Content -Raw -LiteralPath $receiptPath | ConvertFrom-Json
    $workshop = $linkedReceipt.workshop_source
    $overlay = $linkedReceipt.source_overlay
    $indexedEntries = $overlay.redirected_entries + $overlay.exact_source_entries + $overlay.forwarded_entries +
        [int]$overlay.assembly_exception_entries
    if ($overlay.remaining_entries -ne 0 -or $indexedEntries -le 0 -or $indexedEntries -ne $linkedReceipt.indexed_routines -or
        $workshop.verified_hook_sites -le 0 -or $workshop.verified_hook_sites -ne $workshop.verified_code_fixups -or
        $workshop.workshop_reference_sha256 -notmatch '\A[0-9a-f]{64}\z' -or
        (Get-FileHash -LiteralPath $SourceLinkedWorkshop -Algorithm SHA256).Hash -ne $linkedReceipt.candidate_sha256) {
        throw 'The source-linked Workshop executable needs its matching complete build receipt.'
    }
    $linkedRuntime = Join-Path (Split-Path -Parent $SourceLinkedWorkshop) 'PzreWorkshopRuntime.dll'
    $linkedRuntimeHash = (Get-FileHash -LiteralPath $linkedRuntime -Algorithm SHA256).Hash.ToLowerInvariant()
}

$framework = Join-Path $env:WINDIR 'Microsoft.NET\Framework64\v4.0.30319'
$compiler = Join-Path $framework 'csc.exe'
if (!(Test-Path -LiteralPath $compiler -PathType Leaf)) {
    throw 'The Windows .NET Framework 4.8 compiler is required.'
}
if (!$JavaHome) {
    $JavaHome = Split-Path -Parent (Split-Path -Parent (Get-Command javac.exe -ErrorAction Stop).Source)
}
if (!$CMakePath) {
    $CMakePath = (Get-Command cmake.exe -ErrorAction Stop).Source
}
if (!$StockGameJar) {
    $StockGameJar = @(
        if ($FjlAgentJar) {
            $fjlPath = (Resolve-Path -LiteralPath $FjlAgentJar).ProviderPath
            Join-Path (Split-Path -Parent (Split-Path -Parent $fjlPath)) 'projectzomboid.jar'
        }
        # Every Steam library listed by the Steam client, so a game on another drive is found too.
        $steam = (Get-ItemProperty -Path 'HKCU:\Software\Valve\Steam' -Name SteamPath -ErrorAction SilentlyContinue).SteamPath
        if ($steam) {
            $libraries = @($steam)
            $vdf = Join-Path $steam 'steamapps\libraryfolders.vdf'
            if (Test-Path -LiteralPath $vdf -PathType Leaf) {
                $libraries += [regex]::Matches((Get-Content -Raw -LiteralPath $vdf), '"path"\s+"([^"]+)"') |
                    ForEach-Object { $_.Groups[1].Value -replace '\\\\', '\' }
            }
            $libraries | ForEach-Object { Join-Path $_ 'steamapps\common\ProjectZomboid\projectzomboid.jar' }
        }
    ) | Where-Object { $_ -and (Test-Path -LiteralPath $_ -PathType Leaf) } | Select-Object -First 1
    if (!$StockGameJar) {
        throw 'Pass -StockGameJar with the installed Build 42 projectzomboid.jar for the Java renderer types.'
    }
}
$StockGameJar = (Resolve-Path -LiteralPath $StockGameJar).ProviderPath
if (!$FjlAgentJar) {
    # The bridge builds its own PZ:RE-only FJL/ZombieBuddy loader from the
    # vendored sources in fjl/; a stock FJL install is never harvested.
    $fjlTree = Join-Path $PSScriptRoot 'fjl'
    $builtFjl = Join-Path $fjlTree 'loader-agent\build\libs\loader-agent-0.6.19.jar'
    & java -classpath (Join-Path $fjlTree 'gradle\wrapper\gradle-wrapper.jar') org.gradle.wrapper.GradleWrapperMain --offline --no-daemon --max-workers=3 ':loader-agent:jar' --project-dir $fjlTree
    if ($LASTEXITCODE -ne 0 -or !(Test-Path -LiteralPath $builtFjl -PathType Leaf)) {
        throw 'Could not build the vendored FJL agent. Pass -FjlAgentJar to embed a prebuilt agent JAR instead.'
    }
    $FjlAgentJar = $builtFjl
}
$FjlAgentJar = (Resolve-Path -LiteralPath $FjlAgentJar).ProviderPath
$native = Join-Path $PSScriptRoot 'native'
$nativeBuild = Join-Path $PSScriptRoot '.work\native-build'
$nativeRuntime = Join-Path $nativeBuild 'Release\PzreWorkshopRuntime.dll'
# Keep removed Java classes out of incremental packages.
$classes = Join-Path $PSScriptRoot ('.work\java-bridge-classes-' + [guid]::NewGuid().ToString('N'))
$bridgeJar = Join-Path $PSScriptRoot '.work\bridge.jar'
$animationClasses = Join-Path $PSScriptRoot '.work\animation-import-classes'
$animationJar = Join-Path $PSScriptRoot '.work\animation-import.jar'
& $CMakePath -S $native -B $nativeBuild -G 'Visual Studio 17 2022' -A x64 "-DPZRE_JDK=$JavaHome" -DCMAKE_SUPPRESS_REGENERATION=ON
if ($LASTEXITCODE -ne 0) { throw 'Could not configure the native runtime.' }
# Use a complete rebuild for releases and after shared native layout changes.
$nativeFlags = @()
if ($CleanNative) { $nativeFlags += '--clean-first' }
& $CMakePath --build $nativeBuild --config Release --parallel 1 @nativeFlags -- /nodeReuse:false
if ($LASTEXITCODE -ne 0) { throw 'Could not compile the native runtime.' }
if ($linkedReceipt -and (Get-FileHash -LiteralPath $nativeRuntime -Algorithm SHA256).Hash -ne $linkedRuntimeHash) {
    throw 'The compiled Workshop runtime differs from the DLL staged with the source-linked executable.'
}

New-Item -ItemType Directory -Path $classes -Force | Out-Null
# The LWJGL upcall replacement uses the Java 22+ foreign function API, so it
# compiles separately at the current release; everything else stays at 17.
$upcallSource = Join-Path $native 'java\org\lwjgl\system\Upcalls.java'
$javaSource = Get-ChildItem -LiteralPath (Join-Path $native 'java') -Filter '*.java' -File -Recurse |
    Where-Object { $_.FullName -ne $upcallSource }
$javaClasspath = "$FjlAgentJar;$StockGameJar"
# javac reads the sources from an argument file: 300+ full paths overflow Windows' 32767-character command line.
$javaSourceList = Join-Path $PSScriptRoot '.work\java-bridge-sources.txt'
[IO.File]::WriteAllLines($javaSourceList, [string[]]($javaSource.FullName | ForEach-Object { '"' + ($_ -replace '\\', '/') + '"' }))
& (Join-Path $JavaHome 'bin\javac.exe') --release 17 -proc:none -encoding UTF-8 -classpath $javaClasspath -d $classes "@$javaSourceList"
if ($LASTEXITCODE -ne 0) { throw 'Could not compile the Java bridge.' }
& (Join-Path $JavaHome 'bin\javac.exe') --release 25 -proc:none -encoding UTF-8 -classpath "$javaClasspath;$classes" -d $classes $upcallSource
if ($LASTEXITCODE -ne 0) { throw 'Could not compile the LWJGL upcall replacement.' }
& (Join-Path $JavaHome 'bin\jar.exe') --create --file $bridgeJar --manifest (Join-Path $native 'java-agent.mf') -C $classes .
if ($LASTEXITCODE -ne 0) { throw 'Could not package the Java bridge.' }
# The per-build staging directory is only needed until the JAR is complete.
$staged = Get-Item -LiteralPath $classes
if ($staged.Parent.FullName -eq (Join-Path $PSScriptRoot '.work') -and
    $staged.Name -match '^java-bridge-classes-[0-9a-f]{32}$' -and
    !($staged.Attributes -band [IO.FileAttributes]::ReparsePoint)) {
    Remove-Item -LiteralPath $staged.FullName -Recurse -Force
}

New-Item -ItemType Directory -Path $animationClasses -Force | Out-Null
$animationSource = Join-Path $PSScriptRoot 'tools\animation\WorkshopAnimationImport.java'
& (Join-Path $JavaHome 'bin\javac.exe') --release 17 -proc:none -encoding UTF-8 -classpath $StockGameJar -d $animationClasses $animationSource
if ($LASTEXITCODE -ne 0) { throw 'Could not compile the stock animation importer adapter.' }
& (Join-Path $JavaHome 'bin\jar.exe') --create --file $animationJar -C $animationClasses pzre/animation
if ($LASTEXITCODE -ne 0) { throw 'Could not package the animation importer adapter.' }

$source = Get-ChildItem -LiteralPath (Join-Path $PSScriptRoot 'src') -Filter '*.cs' -File
if (!$OutputPath) {
    $packageName = if ($linkedReceipt) { 'PZRE-Workshop-Bridge-SourceLinked.exe' } else { 'PZRE-Workshop-Bridge.exe' }
    $OutputPath = Join-Path (Join-Path $PSScriptRoot 'dist') $packageName
}
$output = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputPath)
New-Item -ItemType Directory -Path (Split-Path -Parent $output) -Force | Out-Null

$references = @('System.Drawing.dll', 'System.Windows.Forms.dll', 'System.IO.Compression.dll',
    'System.IO.Compression.FileSystem.dll', 'System.Web.Extensions.dll', 'System.Numerics.dll', 'System.Numerics.Vectors.dll') |
    ForEach-Object { '/reference:' + (Join-Path $framework $_) }
$icon = Join-Path $PSScriptRoot 'assets\bridge.ico'
$mark = Join-Path $PSScriptRoot 'assets\mark.png'
if (!(Test-Path -LiteralPath $icon -PathType Leaf)) { throw 'assets\bridge.ico is missing.' }
if (!(Test-Path -LiteralPath $mark -PathType Leaf)) { throw 'assets\mark.png is missing.' }
$resources = @(
    '/resource:' + $nativeRuntime + ',Pzre.WorkshopRuntime'
    '/resource:' + $bridgeJar + ',Pzre.JavaBridge'
    '/resource:' + $animationJar + ',Pzre.AnimationImport'
    '/resource:' + $FjlAgentJar + ',Pzre.FjlRuntime'
    '/resource:' + (Join-Path $native 'third_party\lua\LICENSE.txt') + ',Pzre.LuaNotice'
    '/resource:' + (Join-Path $PSScriptRoot 'assets\stock-lua-api-42.23.0.tsv') + ',Pzre.StockLuaApi'
    '/resource:' + (Join-Path $PSScriptRoot 'assets\fork-ui.tsv') + ',Pzre.ForkUi'
    '/resource:' + (Join-Path $PSScriptRoot 'assets\bridge-ui.tsv') + ',Pzre.BridgeUi'
    '/resource:' + (Join-Path $PSScriptRoot 'assets\display-labels.tsv') + ',Pzre.DisplayLabels'
    '/resource:' + $mark + ',Pzre.Mark'
    '/resource:' + (Join-Path $PSScriptRoot 'assets\pzre-re.png') + ',Pzre.Brand'
)

$linkedIdentity = $null
try {
    if ($linkedReceipt) {
        $linkedIdentity = (New-TemporaryFile).FullName
        $identity = @($workshop.workshop_reference_sha256.ToLowerInvariant(),
            $linkedReceipt.candidate_sha256.ToLowerInvariant(), $linkedRuntimeHash) -join "`t"
        [IO.File]::WriteAllText($linkedIdentity, $identity, [Text.Encoding]::ASCII)
        $resources += '/resource:' + $linkedIdentity + ',Pzre.SourceLinkedIdentity'
        $resources += '/resource:' + $SourceLinkedWorkshop + ',Pzre.SourceLinkedWorkshop'
    }
    & $compiler /nologo /target:winexe /platform:x64 /optimize+ /warnaserror+ /win32icon:$icon ("/out:$output") $references $resources $source.FullName
    if ($LASTEXITCODE -ne 0) { throw "Build failed with exit code $LASTEXITCODE." }
}
finally {
    if ($linkedIdentity) { Remove-Item -LiteralPath $linkedIdentity }
}
if ($WithOfflineTranslation) {
    & python -B (Join-Path $PSScriptRoot 'tools\stage_offline.py') (Split-Path -Parent $output)
    if ($LASTEXITCODE -ne 0) { throw "Could not stage the offline language companion." }
}
Get-Item -LiteralPath $output
