[CmdletBinding()]
param([string]$Engine=$env:UE59_ENGINE,[string]$Work=$env:NIGHTSHIFT_WORK,[string]$SDK=$env:UE_SDKS_ROOT)
$ErrorActionPreference='Stop'
. "$PSScriptRoot\Environment.ps1"
$Bin='C:\Program Files (x86)\Microsoft\Edge\Application\msedge.exe'
$Dir=Join-Path "$Work\BrowserTests" ([guid]::NewGuid().ToString('N').Substring(0,10))
New-Item -ItemType Directory -Path $Dir -Force|Out-Null
$Local=[uri]::new((Resolve-Path -LiteralPath "$Source\Docs\index.html").Path).AbsoluteUri
foreach($Size in '1440,1650','405,1800'){
    $Screen="$Dir\shot-$Size.png"
    $Viewport=$Size
    $URL=$Local
    # Edge enforces a 500 CSS pixel minimum top-level width. Use a real narrow viewport in a local frame.
    if($Size -eq '405,1800'){
        $TestPage="$Dir\narrow.html"
        ('<!doctype html><html><meta charset="utf-8"><body style="margin:0;background:#070f17"><iframe style="width:405px;height:2300px;border:none" src="'+$Local+'"></iframe></body></html>') |
            Set-Content -LiteralPath $TestPage -Encoding utf8NoBOM
        $Viewport='530,2300'
        $URL=[uri]::new($TestPage).AbsoluteUri
    }
    $ArgsList=@('--headless=new','--disable-gpu','--force-device-scale-factor=1','--no-first-run','--no-default-browser-check','--disable-background-networking','--disable-component-update','--disable-sync','--hide-scrollbars','--virtual-time-budget=1800',"--user-data-dir=$Dir\profile-$Size","--screenshot=$Screen","--window-size=$Viewport",$URL)
    $p=Start-Process -FilePath $Bin -ArgumentList $ArgsList -WindowStyle Hidden -WorkingDirectory $Dir -Wait -PassThru
    if($p.ExitCode -or !(Test-Path -LiteralPath $Screen)){throw "Check $Dir"}
    Write-Host $Screen
}
