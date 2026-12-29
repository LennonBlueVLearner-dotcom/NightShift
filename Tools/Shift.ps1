[CmdletBinding()]
param(
    [ValidateSet('Build','Generate','Maps','Check','Graphs','Level','All')][string]$Mode='All',
    [string]$Engine=$env:UE59_ENGINE,[string]$Work=$env:NIGHTSHIFT_WORK,[string]$SDK=$env:UE_SDKS_ROOT,
    [ValidateRange(1,24)][int]$Cores=3,
    [switch]$Draft,[string]$Colors
)
$ErrorActionPreference='Stop'
. "$PSScriptRoot\Environment.ps1"
$Packages=@{}
foreach($Name in 'OneLane','PortEcho','ShadeWatch'){
    $Base=if($Name -eq 'OneLane'){'砂闸通行技术'}else{'静港潜行技术'}
    $Local=Join-Path (Split-Path -Parent $Source) $Base
    if(!(Test-Path -LiteralPath "$Local\Plugins\$Name\$Name.uplugin")){$Local=$Source}
    $Packages[$Name]=$Local
}
$Kit="$PSScriptRoot\Kit"
$HostDir="$Work\KitHost"
$Project="$HostDir\ShiftKit.uproject"
$Common+=@('-NullRHI','-NoSound','-unattended','-nopause','-culture=en')
if($Mode -in 'Build','Graphs','All'){
    New-Item -ItemType Directory -Force -Path "$HostDir\Config","$HostDir\Content" | Out-Null
    foreach($Side in @(@("$Kit\Source","$HostDir\Source"),@("$($Packages.OneLane)\Plugins\OneLane","$HostDir\Plugins\OneLane"),
        @("$($Packages.PortEcho)\Plugins\PortEcho","$HostDir\Plugins\PortEcho"),
        @("$($Packages.ShadeWatch)\Plugins\ShadeWatch","$HostDir\Plugins\ShadeWatch"))){
        & robocopy $Side[0] $Side[1] /E /XD Binaries Intermediate Saved __pycache__ /R:1 /W:1 /NFL /NDL /NJH /NJS /NP | Out-Null
        if($LASTEXITCODE -ge 8){throw 'Source staging failed'}
    }
    if(!(Test-Path -LiteralPath $Project) -or (Get-FileHash "$Kit\ShiftKit.uproject").Hash -ne (Get-FileHash $Project).Hash){
        Copy-Item -LiteralPath "$Kit\ShiftKit.uproject" -Destination $Project -Force
    }
    & "$Engine\Build\BatchFiles\Build.bat" ShiftKitEditor Win64 Development "-Project=$Project" "-Log=$Work\KitBuild.log" -NoHotReload -WaitMutex -NoUBA -NoUBALocal -NoXGE "-MaxParallelActions=$Cores" -DisableUnity
    if($LASTEXITCODE){throw 'Kit build failed'}
}
if($Mode -in 'Generate','Graphs','All'){
    $Run=Join-Path "$Work\KitOutput" ([guid]::NewGuid().ToString('N').Substring(0,10))
    if(Test-Path -LiteralPath $Run){throw 'Expected an empty directory'}
    $Dest="$Run\Content\NightShift"
    New-Item -ItemType Directory -Path $Dest | Out-Null
    $Log="$Run\Generate.log"
    & $Editor $Project @Common -run=ShiftSamples "-abslog=$Log" "-ShiftFolder=$Dest" | Out-Null
    $Code=$LASTEXITCODE
    Select-String -LiteralPath $Log -Pattern 'KIT_|: Error:|LogBlueprint: Warning:' | Select-Object -Last 24 | ForEach-Object {$_.Line}
    if($Code -or !(Select-String -LiteralPath $Log -SimpleMatch 'KIT_ASSETS_OK' -Quiet)){throw "See $Log"}
    $Run | Set-Content -LiteralPath "$Work\KitOutput\LastGraphs.txt" -Encoding utf8NoBOM
}
if($Mode -in 'Maps','Level','All'){
    $Graphs=(Get-Content -LiteralPath "$Work\KitOutput\LastGraphs.txt" -Raw).Trim()
    $Probe=Join-Path "$Work\KitTests" ([guid]::NewGuid().ToString('N').Substring(0,10))
    if(Test-Path -LiteralPath $Probe){throw 'Expected a new map project'}
    $Project="$Probe\TryNightShift.uproject"
    $Demo="$Probe\Content\NightShift"
    New-Item -ItemType Directory -Force -Path "$Probe\Plugins",$Demo,"$Probe\Config" | Out-Null
    foreach($Class in 'BP_ShiftGate','BP_Courier','BP_ShiftMode','BP_ShiftHUD'){
        Copy-Item -LiteralPath "$Graphs\Content\NightShift\$Class.uasset" -Destination $Demo
    }
    foreach($Name in $Packages.Keys){
        $Dist="$($Packages[$Name])\Release\$Name-UE5.9-Win64.zip"
        if(Test-Path -LiteralPath $Dist){
            [System.IO.Compression.ZipFile]::ExtractToDirectory($Dist, "$Probe\Plugins")
        }else{
            # Standalone source bundle. Use the kit's compiled Editor plugin.
            $Plugin=New-Item -ItemType Directory -Path "$Probe\Plugins\$Name"
            Copy-Item -LiteralPath "$HostDir\Plugins\$Name\Binaries" -Destination $Plugin -Recurse
            Copy-Item -LiteralPath "$HostDir\Plugins\$Name\$Name.uplugin" -Destination $Plugin
        }
    }
    Copy-Item -LiteralPath "$Source\Config\DefaultInput.ini","$Source\Config\DefaultEngine.ini","$Source\Config\DefaultGame.ini" -Destination "$Probe\Config"
    $Game=Get-Content -LiteralPath "$Source\TryNightShift.uproject" -Raw | ConvertFrom-Json -AsHashtable
    $Edit=$Game.Clone()
    $Edit.Plugins+=@(@{Name='PythonScriptPlugin'; Enabled=$true; TargetAllowList=@('Editor')})
    $Edit | ConvertTo-Json -Depth 5 | Set-Content -LiteralPath $Project -Encoding utf8NoBOM
    New-Item -ItemType File -Path "$Probe\KitProbe.empty" | Out-Null
    Copy-Item -LiteralPath "$Kit\maps.py" -Destination $Probe
    $Log="$Probe\MakeMaps.log"
    $RenderCommon=@($Common|Where-Object {$_ -ne '-NullRHI'})
    if($Draft){
        New-Item -ItemType File -Path "$Probe\UseDraft.empty" |Out-Null
        $RenderCommon=$Common
    }elseif($Colors){
        if(!(Test-Path -LiteralPath "$Colors\M_NS_Lens.uasset")){throw 'Expected finished lens material'}
        Copy-Item -LiteralPath $Colors -Destination "$Demo\Colors" -Recurse
        New-Item -ItemType File -Path "$Probe\UseColors.empty" |Out-Null
        $RenderCommon=$Common
    }else{
        $RenderCommon+=@('-AllowCommandletRendering','-RenderOffscreen','-d3d11')
    }
    & $Editor $Project @RenderCommon -run=pythonscript "-script=$Probe\maps.py" "-abslog=$Log" | Out-Null
    $Code=$LASTEXITCODE
    Select-String -LiteralPath $Log -Pattern 'KIT_|: Error:|LogBlueprint: Warning:' | Select-Object -Last 19 | ForEach-Object {$_.Line}
    if($Code -or !(Select-String -LiteralPath $Log -SimpleMatch 'KIT_MAPS_DONE' -Quiet)){throw "See $Log"}
    $Game | ConvertTo-Json -Depth 5 | Set-Content -LiteralPath $Project -Encoding utf8NoBOM
    $Marker=if($Draft){'LastDraft'}else{'LastMaps'}
    $Probe | Set-Content -LiteralPath "$Work\KitTests\$Marker.txt" -Encoding utf8NoBOM
    Write-Host "KIT_ROOT $Probe"
}
if($Mode -in 'Check','Level','All'){
    $Marker=if($Draft){'LastDraft'}else{'LastMaps'}
    $Probe=(Get-Content -LiteralPath "$Work\KitTests\$Marker.txt" -Raw).Trim()
    foreach($Level in 'NS_Exposed','NS_Sealed','NS_Cover','NS_Trial'){
        $Log="$Probe\$Level.log"
        & $Editor "$Probe\TryNightShift.uproject" "/Game/NightShift/$Level" -game @Common -RenderOffscreen -benchmark -fps=60 -benchmarkseconds=20 "-abslog=$Log" | Out-Null
        if($LASTEXITCODE){throw "See $Log"}
        & python -X utf8 "$Source\Tests\validate.py" $Log
        if($LASTEXITCODE){throw "See $Log"}
    }
    Write-Host "KIT_VERIFIED $Probe"
}

