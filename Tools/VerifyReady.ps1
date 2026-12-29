# Build and test the exact local Ready archive, in a new, isolated project.
[CmdletBinding()]
param(
    [string]$Engine=$env:UE59_ENGINE,[string]$Work=$env:NIGHTSHIFT_WORK,[string]$SDK=$env:UE_SDKS_ROOT,
    [string]$Release,
    [ValidateSet('Editor','Win64','Install','Migration')][string]$Mode='Editor'
)
$ErrorActionPreference='Stop'
. "$PSScriptRoot\Environment.ps1"
if(!$Release){$Release=Join-Path $Source 'Release'}
$File='NightShift-Ready-UE5.9-Win64.zip'
$Archive=Join-Path $Release $File
$Digest=(Get-FileHash -LiteralPath $Archive -Algorithm SHA256).Hash.ToLowerInvariant()
if((Get-Content -LiteralPath "$Release\SHA256SUMS.txt") -notcontains "$Digest  $File"){throw 'SHA-256 mismatch'}
$Zip=[IO.Compression.ZipFile]::OpenRead($Archive)
try{
    foreach($Entry in $Zip.Entries){
        $Key=$Entry.FullName
        if(!$Key.StartsWith('NightShift/') -or $Key -match '\.\.|:|\\|/Saved/|/Source/ShiftKit/'){throw "Unexpected entry $Key"}
    }
}finally{$Zip.Dispose()}
if($Mode -eq 'Install'){
    $Root=Join-Path $Work 'Ready'
    if(Test-Path -LiteralPath "$Root\NightShift"){throw 'The editable project already exists. Choose a new work directory.'}
    foreach($Tag in 'Editor','Win64'){
        $Evidence=Get-Content -LiteralPath "$Source\Docs\Reports\$Tag.json" -Raw | ConvertFrom-Json
        if($Evidence.sha256 -ne $Digest -or $Evidence.maps.Count -ne 4){throw "Verify the $Tag package first"}
    }
}else{
    $Root=Join-Path "$Work\StarterTests" ([guid]::NewGuid().ToString('N').Substring(0,10))
    if(Test-Path -LiteralPath $Root){throw 'Expected a new root'}
}
New-Item -ItemType Directory -Force -Path $Root | Out-Null
[IO.Compression.ZipFile]::ExtractToDirectory($Archive,$Root)
$HostRoot="$Root\NightShift"
$Project="$HostRoot\TryNightShift.uproject"
$Cfg=Get-Content -LiteralPath $Project -Raw | ConvertFrom-Json
$Ids=@($Cfg.Plugins | Where-Object {$_.Enabled} | ForEach-Object {$_.Name} | Sort-Object)
if($Cfg.Modules -or ($Ids -join ',') -ne 'OneLane,PortEcho,ShadeWatch'){throw 'Unexpected project settings'}
if((Get-ChildItem -LiteralPath "$HostRoot\Plugins" -Directory).Count -ne 3){throw 'Expected exactly three plugins'}
$Levels=Get-Content -LiteralPath "$HostRoot\GraphTests.json" -Raw | ConvertFrom-Json
$Maps=foreach($Row in $Levels){
    $Level=$Row.map
    if($Level -notin 'NS_Exposed','NS_Sealed','NS_Cover','NS_Trial'){throw 'Unknown level'}
    if((Get-FileHash -LiteralPath "$HostRoot\Content\NightShift\$Level.umap").Hash -ne $Row.map_sha256){throw "Map changed $Level"}
    "/Game/NightShift/$Level"
}
if($Maps.Count -ne 4){throw 'Missing sample level'}
Write-Host "NS_PROJECT $Mode $Project"
if($Mode -eq 'Install'){exit 0}
if($Mode -eq 'Win64'){
    $MapsArg='-map='+($Maps -join '+')
    $CookArgs='-additionalcookeroptions=-SkipZenStore -NoZenAutoLaunch -DDC=(Local) -ini:EditorPerProjectUserSettings:[/Script/ModelContextProtocol.ModelContextProtocolSettings]:bAutoStartServer=False -ini:Engine:[DevOptions.Shaders]:NumUnusedShaderCompilingThreads=19 -ini:Engine:[DevOptions.Shaders]:PercentageUnusedShaderCompilingThreads=79'
    $Log="$Root\Cook.log"
    # Allow UE to prepare the temporary native editor and game targets for this content-only project.
    & "$Engine\Build\BatchFiles\RunUAT.bat" BuildCookRun -WaitForUATMutex "-project=$Project" -platform=Win64 -clientconfig=Development -build -cook -stage -pak -package $MapsArg -archive "-archivedirectory=$Root\Build" -nop4 -unattended -utf8output -nodebuginfo '-ubtargs=-WaitMutex -NoUBA -NoXGE -MaxParallelActions=3' $CookArgs 2>&1 |
        Tee-Object -FilePath $Log | Out-Null
    if($LASTEXITCODE){
        Select-String -LiteralPath $Log -Pattern 'error |Error:|Result:|Exception:' | Select-Object -Last 10 | ForEach-Object {$_.Line}
        throw "Build failed. Check $Log"
    }
    $Game="$Root\Build\Windows\TryNightShift.exe"
    if(!(Test-Path -LiteralPath $Game)){throw "Missing $Game"}
}
if($Mode -eq 'Migration'){
    $Target="$Root\NewProject"
    New-Item -ItemType Directory -Path $Target | Out-Null
    Copy-Item -LiteralPath "$HostRoot\Plugins","$HostRoot\TryNightShift.uproject" -Destination $Target -Recurse
    # A fresh receiving project with only navigation and the two input class settings.
    $Config=New-Item -ItemType Directory -Path "$Target\Config"
    $Assets=Join-Path $Release 'NightShift-Example.zip'
    $Hash=(Get-FileHash -LiteralPath $Assets).Hash.ToLowerInvariant()
    if((Get-Content -LiteralPath "$Release\SHA256SUMS.txt") -notcontains "$Hash  NightShift-Example.zip"){throw 'Bad example hash'}
    [IO.Compression.ZipFile]::ExtractToDirectory($Assets,$Target)
    Copy-Item -LiteralPath "$Target\NightShift-Nav.ini" -Destination "$Config\DefaultEngine.ini"
    Copy-Item -LiteralPath "$Target\NightShift-Input.ini" -Destination "$Config\DefaultInput.ini"
    $Project="$Target\TryNightShift.uproject"
}
$Results=@()
foreach($Map in $Maps){
    $Level=$Map.Split('/')[-1]
    $Log="$Root\$Level.log"
    $ArgsList=@($Map,'-game','-culture=en','-nosound','-unattended','-NoSplash','-NoAnalytics','-NoCrashDialog','-NoVSync','-RenderOffscreen','-benchmark','-fps=60','-benchmarkseconds=20')
    if($Mode -eq 'Win64'){
        $ArgsList+=@('-NullRHI',('-abslog="'+$Log+'"'))
        $Proc=Start-Process -FilePath $Game -ArgumentList $ArgsList -WindowStyle Hidden -WorkingDirectory (Split-Path -Parent $Game) -Wait -PassThru
        $Code=$Proc.ExitCode
    }else{
        & $Editor $Project @ArgsList @Common -NullRHI "-abslog=$Log" | Out-Null
        $Code=$LASTEXITCODE
    }
    if($Code -or !(Test-Path -LiteralPath $Log)){throw "Launch failed in $Level. Inspect $Log"}
    if(!(Select-String -LiteralPath $Log -SimpleMatch "Game class is 'BP_ShiftMode_C'" -Quiet)){throw "Missing game mode in $Log"}
    $Row=& python -B -X utf8 "$PSScriptRoot\..\Tests\validate.py" $Log
    if($LASTEXITCODE){throw "Check $Log"}
    Write-Host $Row
    $Results+=($Row | ConvertFrom-Json)
}
$Root | Set-Content -LiteralPath "$Work\LastStarter-$Mode.txt" -Encoding utf8NoBOM
if($Results.Count -eq 4){
    $Report=[ordered]@{archive=$File;sha256=$Digest;mode=$Mode;maps=$Results}
    if($Mode -eq 'Migration'){$Report.assetSha256=$Hash}
    $Report | ConvertTo-Json -Depth 5 | Set-Content -LiteralPath "$Source\Docs\Reports\$Mode.json" -Encoding utf8NoBOM
}
Write-Host "NS_PASS $Mode $Digest"
