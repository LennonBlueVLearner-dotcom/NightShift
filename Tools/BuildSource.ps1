# Cook a fresh, source-only project without a prebuilt plugin, generated target or native game module.
[CmdletBinding()]
param(
    [string]$Engine=$env:UE59_ENGINE,[string]$Work=$env:NIGHTSHIFT_WORK,[string]$SDK=$env:UE_SDKS_ROOT,
    [ValidateRange(1,12)][int]$Cores=2,
    [switch]$FromArchive
)
$ErrorActionPreference='Stop'
. "$PSScriptRoot\Environment.ps1"
$Root=Join-Path "$Work\SourceTests" ([guid]::NewGuid().ToString('N').Substring(0,10))
$HostRoot="$Root\NightShift"
if(Test-Path -LiteralPath $Root){throw 'Use a fresh directory'}
New-Item -ItemType Directory -Path $Root -Force|Out-Null
$Project="$HostRoot\TryNightShift.uproject"
$Digest=''
if($FromArchive){
    $File='NightShift-UE5.9-Source.zip'
    $Release=Join-Path $Source 'Release'
    $Zip=Join-Path $Release $File
    $Digest=(Get-FileHash -LiteralPath $Zip).Hash.ToLowerInvariant()
    if((Get-Content "$Release\SHA256SUMS.txt") -notcontains "$Digest  $File"){throw 'Checksum mismatch'}
    $InputZip=[IO.Compression.ZipFile]::OpenRead($Zip)
    try{
        foreach($Part in $InputZip.Entries){
            if(!$Part.FullName.StartsWith('NightShift/') -or $Part.FullName -match '\.\.|:|\\|/Intermediate/|/Saved/|/Binaries/'){
                throw "Unexpected source entry $($Part.FullName)"
            }
        }
    }finally{$InputZip.Dispose()}
    [IO.Compression.ZipFile]::ExtractToDirectory($Zip,$Root)
    & python -B -X utf8 "$HostRoot\Tests\verify.py"
    if($LASTEXITCODE){throw 'Source verification failed'}
    & node "$HostRoot\Tests\page.cjs"
    if($LASTEXITCODE){throw 'Offline page check failed'}
}else{
    New-Item -ItemType Directory -Path $HostRoot | Out-Null
    Copy-Item -LiteralPath "$Source\TryNightShift.uproject","$Source\Config","$Source\Content" -Destination $HostRoot -Recurse
    foreach($Module in 'PortEcho','ShadeWatch','OneLane'){
        $Lib="$Source\Plugins\$Module"
        $Target=New-Item -ItemType Directory -Path "$HostRoot\Plugins\$Module" -Force
        Copy-Item -LiteralPath "$Lib\Source" -Destination $Target -Recurse
        $Descriptor=Get-Content "$Lib\$Module.uplugin" -Raw |ConvertFrom-Json -AsHashtable
        $Descriptor.Remove('Installed')
        $Descriptor.Remove('EngineVersion')
        $Descriptor|ConvertTo-Json -Depth 10|Set-Content "$Target\$Module.uplugin" -Encoding utf8NoBOM
    }
}
foreach($Mod in 'PortEcho','ShadeWatch','OneLane'){
    $Folder="$HostRoot\Plugins\$Mod"
    if((Test-Path "$Folder\Binaries") -or (Test-Path "$Folder\Intermediate") -or
       !(Test-Path "$Folder\Source\$Mod\$Mod.Build.cs") -or (Get-Content "$Folder\$Mod.uplugin" -Raw|ConvertFrom-Json).Installed){
        throw "Not source-only $Mod"
    }
}
$Opt='-additionalcookeroptions=-SkipZenStore -NoZenAutoLaunch -DDC=(Local) -ini:EditorPerProjectUserSettings:[/Script/ModelContextProtocol.ModelContextProtocolSettings]:bAutoStartServer=False -ini:Engine:[DevOptions.Shaders]:NumUnusedShaderCompilingThreads=19 -ini:Engine:[DevOptions.Shaders]:PercentageUnusedShaderCompilingThreads=79'
$Log="$Root\Cook.log"
Write-Host "Source project $Project"
# No explicit map list. Exercise the project's MapsToCook settings.
& "$Engine\Build\BatchFiles\RunUAT.bat" BuildCookRun -WaitForUATMutex "-project=$Project" -platform=Win64 -clientconfig=Development -build -cook -stage -pak -package -archive "-archivedirectory=$Root\Build" -nop4 -unattended -utf8output -nodebuginfo "-ubtargs=-WaitMutex -NoUBA -NoXGE -MaxParallelActions=$Cores" $Opt 2>&1 |
    Tee-Object -FilePath $Log | Out-Null
if($LASTEXITCODE){
    Select-String -LiteralPath $Log -Pattern 'error |Error:|Result:|Exception:'|Select-Object -Last 10|ForEach-Object {$_.Line}
    throw "Build failed. Check $Log"
}
$Game="$Root\Build\Windows\TryNightShift.exe"
$Results=@()
foreach($Level in 'NS_Exposed','NS_Sealed','NS_Cover','NS_Trial'){
    $Log="$Root\$Level.log"
    $Options=@('-game','-culture=en','-nosound','-unattended','-NoSplash','-NoAnalytics','-NoCrashDialog','-NoVSync','-RenderOffscreen','-NullRHI','-benchmark','-fps=60','-benchmarkseconds=20',('-abslog="'+$Log+'"'))
    if($Level -ne 'NS_Exposed'){$Options=@("/Game/NightShift/$Level")+$Options}
    $Proc=Start-Process -FilePath $Game -ArgumentList $Options -WindowStyle Hidden -WorkingDirectory (Split-Path -Parent $Game) -Wait -PassThru
    if($Proc.ExitCode){throw "Check $Log"}
    $TestRoot=if($FromArchive){$HostRoot}else{$Source}
    $Value=& python -B -X utf8 "$TestRoot\Tests\validate.py" $Log
    if($LASTEXITCODE){throw "Check $Log"}
    $Row=$Value|ConvertFrom-Json
    if($Row.map -ne $Level){throw "Unexpected startup map $Log"}
    $Results+=$Row
    Write-Host $Value
}
$Proof=[ordered]@{sha256=$Digest;target="Win64 Development";precompiled=$false;maps=$Results}
$Proof|ConvertTo-Json -Depth 7|Set-Content -LiteralPath "$Root\SourceBuild.json" -Encoding utf8NoBOM
$Root|Set-Content -LiteralPath "$Work\LastSource.txt" -Encoding utf8NoBOM
if($FromArchive){Copy-Item -LiteralPath "$Root\SourceBuild.json" -Destination "$Source\Docs\Reports\SourceBuild.json" -Force}
Write-Host "NS_FROM_SOURCE $Game"
