# Cut four real 1080p UE recordings at normal speed. Controls in the final segment come from Trials.ps1.
[CmdletBinding()]
param(
    [string]$Engine=$env:UE59_ENGINE,[string]$Work=$env:NIGHTSHIFT_WORK,[string]$SDK=$env:UE_SDKS_ROOT,
    [string]$FFmpeg
)
$ErrorActionPreference='Stop'
. "$PSScriptRoot\Environment.ps1"
if(!$FFmpeg){$FFmpeg=(Get-Command ffmpeg -ErrorAction SilentlyContinue).Source}
if(!$FFmpeg){throw 'Supply -FFmpeg'}
$Video="$Source\Docs\NightShift.mp4"
$Parts=@()
$Graph=@()
$Frames=@{}
$Rows=@(
    @('watch',12,210),@('sealed',34,135),@('cover',34,135),@('timed',12,420)
)
$Clips=@()
foreach($Row in $Rows){
    $Trial=$Row[0]
    $Dir=(Get-Content "$Work\Pilot\Reel-$Trial.txt" -Raw).Trim()
    $Events="$Dir\$Trial.log"
    & python -B -X utf8 "$Source\Tests\trial.py" $Events $Trial 30
    if($LASTEXITCODE){throw "Unexpected recording events $Trial"}
    $Seq=Join-Path $Dir 'Saved\Screenshots\WindowsEditor'
    if(!(Test-Path -LiteralPath "$Seq\MovieFrame00000.png")){throw "No frame #0 in $Seq"}
    $Frames[$Trial]=$Seq
    $Length=($Row[2]/30.0).ToString([CultureInfo]::InvariantCulture)
    $Parts+=@('-framerate','30','-threads','2','-start_number',$Row[1].ToString(),'-t',$Length,'-i',"$Seq\MovieFrame%05d.png")
    $Idx=$Clips.Count
    $Graph+="[$Idx" + ":v]trim=end_frame=$($Row[2]),setpts=PTS-STARTPTS[v$Idx]"
    $Clips+=[ordered]@{clip=$Trial;first=$Row[1];frames=$Row[2];fps=30}
}
$Graph+='[v0][v1][v2][v3]concat=n=4:v=1:a=0[cut]'
& $FFmpeg -nostdin -hide_banner -loglevel error -y @Parts -filter_complex ($Graph -join ';') -map '[cut]' -an -c:v libx264 -threads 3 -crf 16 -preset fast -pix_fmt yuv420p -movflags +faststart -metadata title='Night Shift / UE 5.9' $Video
if($LASTEXITCODE){throw 'Encoding failed'}
$Check=& $FFmpeg -nostdin -hide_banner -loglevel error -nostats -xerror -threads 3 -i $Video -progress pipe:1 -f null -
if($LASTEXITCODE -or $Check -notcontains 'frame=900' -or $Check -notcontains 'out_time_us=30000000'){throw "Check final video. $Check"}
foreach($Item in @(@('watch',76,'watch'),@('watch',209,'lock'),@('sealed',82,'sealed'),@('cover',79,'cover'),@('timed',275,'timed'),@('timed',413,'clear'))){
    $Input=Join-Path $Frames[$Item[0]] ('MovieFrame{0:00000}.png' -f $Item[1])
    Copy-Item -LiteralPath $Input -Destination "$Source\Docs\Frames\$($Item[2]).png" -Force
}
[ordered]@{sha256=(Get-FileHash -LiteralPath $Video).Hash.ToLowerInvariant();frames=900;seconds=30;clips=$Clips} |
    ConvertTo-Json -Depth 4 |Set-Content -LiteralPath "$Source\Docs\Reports\Film.json" -Encoding utf8NoBOM
Write-Host "NS_FILM_OK $Video"
