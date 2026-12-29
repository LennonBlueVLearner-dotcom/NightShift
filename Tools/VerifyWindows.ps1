# Verify and exercise the final distributable through the same bootstrapper as the launcher.
[CmdletBinding()]
param(
    [string]$Engine=$env:UE59_ENGINE,[string]$Work=$env:NIGHTSHIFT_WORK,[string]$SDK=$env:UE_SDKS_ROOT,
    [string]$Release,[switch]$Install,[switch]$Existing
)
$ErrorActionPreference='Stop'
. "$PSScriptRoot\Environment.ps1"
if(!$Release){$Release=Join-Path $Source 'Release'}
$Zip=Join-Path $Release 'NightShift-Windows.zip'
$SHA=(Get-FileHash -LiteralPath $Zip -Algorithm SHA256).Hash.ToLowerInvariant()
if((Get-Content -LiteralPath "$Release\SHA256SUMS.txt") -notcontains "$SHA  NightShift-Windows.zip"){throw 'Bad hash'}
$Id=[guid]::NewGuid().ToString('N').Substring(0,10)
$Dest=if($Install -or $Existing){"$Work\Pack"}else{"$Work\Verify-$Id"}
if(!$Existing -and (Test-Path -LiteralPath $Dest)){throw 'A new directory is required. Keep existing games intact.'}
$Archive=[IO.Compression.ZipFile]::OpenRead($Zip)
try{
    foreach($Entry in $Archive.Entries){
        $Name=$Entry.FullName
        if($Name -match '\.\.|:|\\|/Saved/' -or (!$Name.StartsWith('Windows/') -and $Name -ne '试玩说明.txt')){throw "Unexpected entry $Name"}
        if($Existing){
            $File=Join-Path $Dest $Name
            $Data=$Entry.Open()
            try{if((Get-FileHash -LiteralPath $File).Hash -ne (Get-FileHash -InputStream $Data).Hash){throw "Changed $File"}}
            finally{$Data.Dispose()}
        }
    }
}finally{$Archive.Dispose()}
if(!$Existing){[IO.Compression.ZipFile]::ExtractToDirectory($Zip,$Dest)}
$Game=Join-Path $Dest 'Windows\TryNightShift.exe'
if(!(Test-Path -LiteralPath $Game)){throw 'Missing game executable'}
$Result=@()
foreach($Hz in 30,60,120){
    foreach($Level in 'NS_Exposed','NS_Sealed','NS_Cover','NS_Trial'){
        $Log="$Dest\Check-$Hz-$Level.log"
        $Options=@('-unattended','-NoSplash','-NoAnalytics','-NoCrashDialog','-nosound','-NoScreenMessages','-benchmark',"-fps=$Hz",'-benchmarkseconds=20','-windowed','-RenderOffscreen','-NoVSync','-ForceRes','-ResX=1440','-ResY=810',('-abslog="'+$Log+'"'))
        if($Level -ne 'NS_Exposed'){$Options=@("/Game/NightShift/$Level")+$Options}
        if($Hz -eq 60 -and $Level -eq 'NS_Exposed'){$Options+='-d3d11'}else{$Options+='-NullRHI'}
        $Test=Start-Process -FilePath $Game -ArgumentList $Options -WorkingDirectory (Split-Path -Parent $Game) -WindowStyle Hidden -Wait -PassThru
        if($Test.ExitCode -ne 0 -or !(Test-Path -LiteralPath $Log)){throw "Bootstrapper failed in $Log"}
        $Value=& python -B -X utf8 "$Source\Tests\validate.py" $Log
        if($LASTEXITCODE){throw "Check $Log"}
        $Checked=$Value | ConvertFrom-Json -AsHashtable
        if($Checked.map -ne $Level){throw "Loaded a different map in $Log"}
        $Checked.fps=$Hz
        $Checked.renderer=if($Options -contains '-d3d11'){'D3D11'}else{'NullRHI'}
        $Result+=$Checked
        Write-Host "NS_DEPLOY $Hz $Level delivered=$($Checked.counts.delivered) renderer=$($Checked.renderer)"
    }
}
[ordered]@{sha256=$SHA;tests=$Result}|ConvertTo-Json -Depth 7|Set-Content -LiteralPath "$Source\Docs\Reports\Windows.json" -Encoding utf8NoBOM
Write-Host "NS_GAME $Game"
