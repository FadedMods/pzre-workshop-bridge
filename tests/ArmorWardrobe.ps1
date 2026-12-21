param(
    [Parameter(Mandatory=$true)][string]$Bridge,
    [Parameter(Mandatory=$true)][string]$ModRoot,
    [Parameter(Mandatory=$true)][string]$BakeLog
)
$ErrorActionPreference='Stop'
$assembly=[Reflection.Assembly]::LoadFrom((Resolve-Path $Bridge).Path)
$flags=[Reflection.BindingFlags]'Static,NonPublic'
$stage=$assembly.GetType('PzreWorkshopBridge.ItemBake').GetMethod('StageClothingLocations',$flags)
$publish=$assembly.GetType('PzreWorkshopBridge.BakeCache').GetMethod('PublishStaged',$flags)
$work=Join-Path ([IO.Path]::GetTempPath()) ('ArmorCheck-'+[Guid]::NewGuid().ToString('N'))
$null=New-Item -ItemType Directory -Path $work
$names=[Collections.Generic.HashSet[string]]::new([StringComparer]::OrdinalIgnoreCase)
foreach($line in Get-Content $BakeLog){
    if($line -match 'no script item wears (APK_\S+)'){ $null=$names.Add($Matches[1]) }
}
if(!$names.Count){throw 'Expected a baseline log with unassigned clothing'}
$slots=[Collections.Generic.Dictionary[string,string]]::new()
foreach($file in Get-ChildItem (Join-Path $ModRoot '42\media\scripts') -File -Recurse -Filter '*.txt'){
    $path=Join-Path $work 'test.txt'
    Copy-Item -LiteralPath $file.FullName -Destination $path -Force
    $stage.Invoke($null,@($path.PSObject.BaseObject,$names.PSObject.BaseObject,$slots.PSObject.BaseObject))
}
if($slots['APK_6B6_Helmet'] -ne 'apk:3/4hat'){throw 'Lost custom helmet slot'}
"Recovered $($slots.Count)/$($names.Count) clothing records in staging"
$cache=Join-Path $work 'cache'
$argsList=[object[]]::new(3)
$argsList[0]=$work.PSObject.BaseObject
$argsList[1]=$cache.PSObject.BaseObject
$argsList[2]=[string[]]@('test.txt')
$hash=(Get-FileHash $path).Hash
$publish.Invoke($null,$argsList)
if((Test-Path $path) -or !(Test-Path "$cache\.ready") -or (Get-FileHash "$cache\test.txt").Hash -ne $hash){throw 'Cache publish failed'}
'Verified staged cache contents and ready marker'
