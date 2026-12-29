# Exercise real input events using a separate copy of the editor-only kit.
[CmdletBinding()]
param(
    [string]$Engine=$env:UE59_ENGINE,[string]$Work=$env:NIGHTSHIFT_WORK,[string]$SDK=$env:UE_SDKS_ROOT,
    [ValidateSet('watch','sealed','cover','timed','early','occupant','intrusion','cut','resume','cycle','inputs','all')][string]$Case='all',
    [ValidateSet(30,60,120)][int]$FPS=60,
    [switch]$Record,
    [string]$MapDir
)
$ErrorActionPreference='Stop'
. "$PSScriptRoot\Environment.ps1"
if(!$MapDir){$MapDir=(Get-Content -LiteralPath "$Work\KitTests\LastMaps.txt" -Raw).Trim()}
if($FPS -ne 60 -and $Case -notin 'timed','early','inputs','watch','cover','sealed'){throw 'Frame-indexed controls need 60 fps'}
if($Record -and ($FPS -ne 30 -or $Case -notin 'watch','sealed','cover','timed','early')){throw 'Use -FPS 30 and pick one recording case'}
$Draw=if($Record){@('-d3d11','-windowed','-ForceRes','-NoScreenMessages','-NoVSync','-ResX=1920','-ResY=1080','-DumpMovie')}else{@('-NullRHI')}
$HostDir="$Work\KitHost"
$Run=Join-Path "$Work\Pilot" ([guid]::NewGuid().ToString('N').Substring(0,10))
$Project="$Run\ShiftKit.uproject"
if(Test-Path -LiteralPath $Run){throw "Folder exists $Run"}
New-Item -ItemType Directory -Path $Run,"$Run\Plugins","$Run\Content" -Force|Out-Null
Copy-Item -LiteralPath "$HostDir\ShiftKit.uproject","$HostDir\Binaries" -Destination $Run -Recurse
Copy-Item -LiteralPath "$Source\Config" -Destination $Run -Recurse
Copy-Item -LiteralPath "$MapDir\Content\NightShift" -Destination "$Run\Content" -Recurse
foreach($Id in 'PortEcho','OneLane','ShadeWatch'){
    New-Item -ItemType Directory -Path "$Run\Plugins\$Id"|Out-Null
    Copy-Item -LiteralPath "$HostDir\Plugins\$Id\$Id.uplugin","$HostDir\Plugins\$Id\Binaries" -Destination "$Run\Plugins\$Id" -Recurse
}
Write-Host "NS_PILOT $Run"
foreach($Kind in 'watch','sealed','cover','cut','resume','timed','early','occupant','intrusion','cycle'){
    if($Case -ne 'all' -and $Case -ne $Kind -and !($Case -eq 'inputs' -and $Kind -in 'early','timed')){continue}
    $Map=switch($Kind){'timed'{'NS_Trial'} 'early'{'NS_Trial'} 'sealed'{'NS_Sealed'} 'cover'{'NS_Cover'} default{'NS_Exposed'}}
    $Log="$Run\$Kind.log"
    & $Editor $Project "/Game/NightShift/$Map" @Common -game @Draw -NoSound -unattended -nopause -RenderOffscreen -culture=en -benchmark "-fps=$FPS" -benchmarkseconds=21 "-NightTest=$Kind" "-abslog=$Log" | Out-Null
    if($LASTEXITCODE){throw "Launch failed. Check $Log"}
    Select-String -LiteralPath $Log -Pattern 'NS_STAGE|NS_INPUT|NS_OCCUPANT|: Error:'|Select-Object -Last 12|ForEach-Object {$_.Line}
    & python -B -X utf8 "$Source\Tests\trial.py" $Log $Kind $FPS
    if($LASTEXITCODE){throw "Inspect $Log"}
}
if($Record){
    $Frames=@(Get-ChildItem -LiteralPath "$Run\Saved\Screenshots" -Recurse -Filter 'MovieFrame*.png' -File)
    if($Frames.Count -lt 625){throw 'Short capture'}
    $Run|Set-Content -LiteralPath "$Work\Pilot\Reel-$Case.txt" -Encoding utf8NoBOM
}
if($Case -eq 'inputs'){$Run | Set-Content -LiteralPath "$Work\Pilot\Inputs-$FPS.txt" -Encoding utf8NoBOM}
if($Case -eq 'all'){$Run|Set-Content -LiteralPath "$Work\Pilot\Last.txt" -Encoding utf8NoBOM}
Write-Host "NS_OK $Run"
