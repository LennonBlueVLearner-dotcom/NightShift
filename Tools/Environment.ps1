# Common build and test environment. Caller supplies optional Work, SDK and Engine.
$Source=Split-Path -Parent $PSScriptRoot
if(!$Work){$Work=Join-Path $Source '.work\Unreal'}
$Work=[IO.Path]::GetFullPath($Work)
if(!$Engine){
    $Engine=@("$HOME\Epic Games\UE_5.9\Engine","$env:ProgramFiles\Epic Games\UE_5.9\Engine") |
        Where-Object {Test-Path -LiteralPath "$_\Binaries\Win64\UnrealEditor-Cmd.exe"} | Select-Object -First 1
}
if(!$Engine){throw 'Use -Engine <UE_5.9\Engine>'}
if($SDK){$env:UE_SDKS_ROOT=$SDK}
New-Item -ItemType Directory -Force -Path "$Work\Temp","$Work\DDC" | Out-Null
$env:TEMP="$Work\Temp"
$env:TMP=$env:TEMP
[Environment]::SetEnvironmentVariable('UE-LocalDataCachePath',"$Work\DDC")
$env:UE_LocalDataCachePath="$Work\DDC"
$Editor="$Engine\Binaries\Win64\UnrealEditor-Cmd.exe"
$Common=@('-DDC=(Local)',"-LocalDataCachePath=$Work\DDC",'-NoZenAutoLaunch','-NoLiveCoding','-NoP4','-NoAssetRegistryCache','-NoSaveLayout','-NoEpicPortal','-NoSteam','-NoAnalytics','-NoSplash','-NoCrashDialog','-ini:EditorPerProjectUserSettings:[/Script/ModelContextProtocol.ModelContextProtocolSettings]:bAutoStartServer=False','-ini:Engine:[DevOptions.Shaders]:NumUnusedShaderCompilingThreads=19','-ini:Engine:[DevOptions.Shaders]:PercentageUnusedShaderCompilingThreads=79')

$Work=Join-Path $Work "Night"
New-Item -ItemType Directory -Force -Path $Work | Out-Null
