# Capture real, progressing UE frames. The source-project folder is copied before launching.
[CmdletBinding()]
param(
    [string]$Engine=$env:UE59_ENGINE,[string]$Work=$env:NIGHTSHIFT_WORK,[string]$SDK=$env:UE_SDKS_ROOT,
    [ValidateSet('NS_Exposed','NS_Sealed','NS_Cover','NS_Trial','all')][string]$Level='NS_Exposed',
    [string]$MapDir,
    [ValidateRange(800,2560)][int]$Width=1440,
    [ValidateRange(450,1440)][int]$Height=810,
    [int]$Seconds=8
)
$ErrorActionPreference='Stop'
. "$PSScriptRoot\Environment.ps1"
if(!$MapDir){$MapDir=(Get-Content -LiteralPath "$Work\KitTests\LastMaps.txt" -Raw).Trim()}
$Run=Join-Path "$Work\Frames" ([guid]::NewGuid().ToString('N').Substring(0,10))
Write-Host "NS_CAPTURE $Run"
foreach($Name in 'NS_Exposed','NS_Sealed','NS_Cover','NS_Trial'){
    if($Name -ne $Level -and $Level -ne 'all'){continue}
    $View="$Run\$Name"
    if(Test-Path -LiteralPath $View){throw "Expected fresh folder"}
    New-Item -ItemType Directory -Path $View -Force|Out-Null
    Copy-Item -LiteralPath "$MapDir\TryNightShift.uproject","$MapDir\Config","$MapDir\Content","$MapDir\Plugins" -Destination $View -Recurse
    $Log="$View\Capture.log"
    & $Editor "$View\TryNightShift.uproject" "/Game/NightShift/$Name" @Common -game -d3d11 -RenderOffscreen -NoSound -unattended -nopause -culture=en -NoVSync -benchmark -fps=30 "-benchmarkseconds=$Seconds" -windowed -ForceRes "-ResX=$Width" "-ResY=$Height" -NoScreenMessages -DumpMovie "-abslog=$Log" | Out-Null
    if($LASTEXITCODE){throw "Inspect $Log"}
    $Seq=@(Get-ChildItem -LiteralPath "$View\Saved\Screenshots" -File -Recurse -Filter 'MovieFrame*.png'|Sort-Object Name)
    if($Seq.Count -lt ($Seconds*30-10)){throw "Missing frames. Inspect $Log"}
    if(!(Select-String -LiteralPath $Log -SimpleMatch 'NS admitted' -Quiet)){throw 'No vehicles'}
    if(Select-String -LiteralPath $Log -Pattern 'Blueprint Runtime Error|: Error:|Ensure condition failed' -Quiet){throw "Inspect $Log"}
    Write-Host "NS_FILM $Name $($Seq.Count) $($Seq[0].FullName)"
    foreach($Tag in @{Before=21;Crossing=78;Stopped=205}.GetEnumerator()){
        $Shot=$Seq[$Tag.Value]
        if($Shot){Copy-Item -LiteralPath $Shot.FullName -Destination "$Run\${Name}_$($Tag.Key).png"}
    }
}
$Run|Set-Content -LiteralPath "$Work\Frames\Last.txt" -Encoding utf8NoBOM
