# Sound packs contain data only. No script or program is imported from a car.
$script:Loops=@('idle','low','mid','high')
$script:Shifts=@('dsg1','dsg2','down1','down2')
function CheckWave([byte[]]$b,$name){
    $limit=if($name -in $script:Shifts){19200}else{1920000}
    $u={param($i) [BitConverter]::ToUInt32($b,$i)}
    if($b.Length -lt 46 -or $b.Length -gt ($limit+44) -or $b.Length%2 -or
       (&$u 0) -ne 0x46464952 -or (&$u 4) -ne ($b.Length-8) -or (&$u 8) -ne 0x45564157 -or
       (&$u 12) -ne 0x20746d66 -or (&$u 16) -ne 16 -or (&$u 20) -ne 65537 -or
       (&$u 24) -ne 48000 -or (&$u 28) -ne 96000 -or (&$u 32) -ne 1048578 -or
       (&$u 36) -ne 0x61746164 -or (&$u 40) -ne ($b.Length-44)){
        throw "Invalid $name.wav. Use mono PCM, 48 kHz, 16 bit, standard WAV header."
    }
}
function SavePack($items,$prefix,$dest,$reader,$model){
    $rows=@($items|Where-Object {$_.Path.StartsWith($prefix,[StringComparison]::OrdinalIgnoreCase) -and $_.Path -match '/idle\.wav$'})
    if(!$rows.Count){return}
    if($rows.Count -ne 1 -or $model -notmatch '^[a-f0-9]{16}$'){throw 'Sound needs a single WAV set and a 16-digit model hash.'}
    $dir=$rows[0].Path -replace 'idle\.wav$',''
    $folder=Join-Path $dest 'hazey-sound'
    $null=[IO.Directory]::CreateDirectory($folder)
    $count=0
    foreach($n in ($script:Loops+$script:Shifts)){
        $row=@($items|Where-Object {$_.Path -eq "$dir$n.wav"})
        if(!$row.Count -and $n -in $script:Shifts){continue}
        if($row.Count -ne 1 -or $row[0].Size -gt 1920044){throw "Missing, duplicate or oversized $n.wav"}
        $data=& $reader $row[0]
        CheckWave $data $n
        [IO.File]::WriteAllBytes((Join-Path $folder "$n.wav"),$data)
        $count++
    }
    if($count -notin 4,8){throw 'Use all four shift sounds or leave them all out.'}
    $rpm='850,2100,3500,5300,5550'
    $cfg=@($items|Where-Object {$_.Path -eq ($dir+'rpm.txt')})
    if($cfg.Count){
        if($cfg.Count -ne 1 -or $cfg[0].Size -gt 80){throw 'Invalid rpm.txt'}
        $rpm=[Text.Encoding]::ASCII.GetString((& $reader $cfg[0])).Trim()
    }
    TestRPM $rpm
    [IO.File]::WriteAllText((Join-Path $folder 'rpm.txt'),$rpm)
}
function TestRPM($rpm){
    if($rpm -notmatch '^[1-9][0-9]{2,4}(,[1-9][0-9]{2,4}){4}$'){throw 'Expected five RPM values in rpm.txt'}
    $last=0
    foreach($v in $rpm.Split(',')){if([int]$v -le $last -or [int]$v -gt 25000){throw 'RPM must increase up to 25000.'};$last=[int]$v}
}
function PackInfo($c){
    $d=Join-Path $c.Dir 'hazey-sound'
    if(!$c.Model -or $c.Broken -or !(Exists (Join-Path $d 'rpm.txt'))){return}
    $rpm=[IO.File]::ReadAllText((Join-Path $d 'rpm.txt'))
    TestRPM $rpm
    $waves=@{}
    foreach($n in ($script:Loops+$script:Shifts)){
        $f=Join-Path $d "$n.wav"
        if($n -in $script:Shifts -and !(Exists $f)){continue}
        if(([IO.FileInfo]$f).Length -gt 1920044){throw 'WAV too large'}
        $b=[IO.File]::ReadAllBytes($f)
        CheckWave $b $n
        $waves[$n]=$b
    }
    if($waves.Count -notin 4,8){throw 'Incomplete shift sounds'}
    @{Waves=$waves;RPM=$rpm.Split(',');Key=$c.Model.Substring(2).ToUpperInvariant()}
}
# The folder in the launcher folder where VISE is: next to vodka.exe or larp.exe, or in bin-test or bin. $null = no VISE.
function ViseRoot {
    if(!$script:Base){return $null}
    foreach($r in 'bin-test','','bin'){
        if(Exists (Join-Path (Join-Path $script:Base $r) 'vise_core.dll')){return $r}
    }
    return $null
}
$script:ViseSeen=@{}
function ViseProblem {
    $r=ViseRoot
    if($null -eq $r){return 'Custom sound needs VISE. Install VISE in your launcher first (free, on GitHub).'}
    $v=(Join-Path $script:Base $r).TrimEnd('\')
    try{
        $lib="$v\scripts\lib\audio.luau";$asi="$v\plugins\vise-luau.asi"
        if(!(Exists $asi)){return 'VISE has no script loader (plugins\vise-luau.asi). Install VISE again.'}
        if(!(Exists $lib)){return 'VISE has no audio library (scripts\lib\audio.luau). Update VISE.'}
        # Not tied to one version of VISE: what counts is that it can play engine sounds.
        $key="$asi|$(([IO.FileInfo]$asi).Length)|$([IO.File]::GetLastWriteTimeUtc($asi).Ticks)"
        if(!$script:ViseSeen.ContainsKey($key)){
            $script:ViseSeen[$key]=[Text.Encoding]::GetEncoding(28591).GetString([IO.File]::ReadAllBytes($asi)).Contains('engine_bind')
        }
        $t=[IO.File]::ReadAllText($lib)
        if(!$script:ViseSeen[$key] -or $t -notmatch 'function Audio\.register_model_engine' -or $t -notmatch 'function Audio\.tick_player_engine'){return 'This VISE is too old for custom sound. Update VISE.'}
    }catch{return 'Cannot read VISE files.'}
    return ''
}
function SoundState {
    Join-Path $script:Mods 'hazeyloader\audio-state.json'
}
function SoundIndex {
    $p=SoundState
    if(Exists $p){
        $i=[IO.File]::ReadAllText($p)|ConvertFrom-Json
        # up to 0.7.1 the files were always in bin-test
        if($null -eq $i.root){$i|Add-Member -Force NoteProperty root 'bin-test'}
        return $i
    }
    [pscustomobject]@{ids=@();files=@();root=''}
}
function SafeSoundPath($rel,$root){
    if($root -notin '','bin-test','bin'){throw 'Invalid sound folder'}
    if($rel -notmatch '^(plugins/HazeyGear\.asi|scripts/HazeyAudio\.luau|scripts/hazey_audio/[0-9A-F]{16}/(idle|low|mid|high|dsg[12]|down[12])\.wav)$'){throw 'Invalid sound path'}
    $p=$script:Base
    foreach($part in ($(if($root){"$root/"})+$rel).Split('/')){
        $p=Join-Path $p $part
        if((Exists $p) -and ((Get-Item -Force -LiteralPath $p).Attributes -band [IO.FileAttributes]::ReparsePoint)){throw "Linked path skipped: $part"}
    }
    $p
}
function WriteSound($path,[byte[]]$data){
    $null=[IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($path))
    $stream=[IO.File]::Open($path,'CreateNew','Write','None')
    try{$stream.Write($data,0,$data.Length)}catch{$stream.Dispose();[IO.File]::Delete($path);throw}finally{$stream.Dispose()}
}
function SetAudio($id,[bool]$enable){
    MustBeClosed
    $old=SoundIndex
    $root=ViseRoot
    if($null -eq $root){$root=$old.root}
    $ids=@($old.ids|Where-Object {$_ -and $_ -ne $id})
    if($enable){
        $problem=ViseProblem
        if($problem){throw $problem}
        $ids+=$id
    }elseif($id -notin $old.ids){return}
    $out=@{}
    $lua="local Audio = require('audio')`nif not vise.audio or not vise.audio.engine_bind then return end`n"
    foreach($key in $ids){
        $c=GetCar $key
        $a=PackInfo $c
        if(!$c.On -or !$a){throw "No active car with a valid sound pack: $key"}
        $hash=$a.Key
        if($hash -eq '333933EF5F5740D8' -and ((Exists (Join-Path $script:Base "$root\scripts\S65W222_V12.luau")) -or (Exists (Join-Path $script:Base "$root\plugins\S65W222Gear.asi")))){throw 'Manual S65 audio already installed. Move the standalone S65 script and ASI aside first to avoid double sound.'}
        $prefix="hazey_audio/$hash"
        foreach($n in $a.Waves.Keys){$out.Add("scripts/$prefix/$n.wav",$a.Waves[$n])}
        if($a.Waves.Count -eq 8){$out['plugins/HazeyGear.asi']=OwnFile 'HazeyGear.asi'}
        $lua+="Audio.register_model_engine('0x$hash', { loops = {`n"
        for($i=0;$i -lt 4;$i++){
            $lua+="{path='$prefix/$($script:Loops[$i]).wav',rpm=$($a.RPM[$i])},`n"
        }
        $lua+="},ref_rpm=$($a.RPM[4]),volume=0.70,near=2.0,far=55.0})`n"
    }
    if($ids.Count){$out['scripts/HazeyAudio.luau']=[Text.Encoding]::ASCII.GetBytes($lua+"vise.on_tick(function() Audio.tick_player_engine() end)`n")}
    $before=@{};$after=@{};$records=@()
    foreach($row in $old.files){
        $p=SafeSoundPath $row.path $old.root
        if(Exists $p){
            $b=[IO.File]::ReadAllBytes($p)
            if((HashBytes $b) -ne $row.sha){throw "Existing audio file changed outside the loader. Back it up and move it aside first: $p"}
            $before[$p]=$b
        }
    }
    foreach($rel in $out.Keys){
        $p=SafeSoundPath $rel $root
        if((Exists $p) -and !$before.ContainsKey($p)){throw "Audio file already exists. Move it aside first: $p"}
        $after[$p]=$out[$rel]
        $records+=@{path=$rel;sha=(HashBytes $out[$rel])}
    }
    $state=SoundState
    if(Exists $state){$before[$state]=[IO.File]::ReadAllBytes($state)}
    if($ids.Count){$after[$state]=[Text.Encoding]::UTF8.GetBytes((@{root=$root;ids=$ids;files=$records}|ConvertTo-Json -Depth 5))}
    $written=@();$removed=@()
    try{
        foreach($p in $before.Keys){
            if($after.ContainsKey($p) -and (HashBytes $before[$p]) -eq (HashBytes $after[$p])){$after.Remove($p);continue}
            [IO.File]::Delete($p);$removed+=$p
        }
        foreach($p in $after.Keys){WriteSound $p $after[$p];$written+=$p}
    }catch{
        foreach($p in $written){[IO.File]::Delete($p)}
        foreach($p in $removed){WriteSound $p $before[$p]}
        throw
    }
}
function ChooseAudio($id,[bool]$enable){
    $c=GetCar $id
    MustBeClosed
    if(!$c.HasAudio){throw 'This car has no complete audio pack.'}
    if(!$enable -or ($c.On -and !(ViseProblem))){SetAudio $id $enable}
    $off=Join-Path $c.Dir 'hazey-sound/off'
    if($enable){if(Exists $off){[IO.File]::Delete($off)}}
    elseif($c.HasAudio){[IO.File]::WriteAllText($off,'off')}
    Refresh
}
function EnablePack($id){
    $c=GetCar $id
    if($c.HasAudio -and !(Exists (Join-Path $c.Dir 'hazey-sound/off')) -and !(ViseProblem)){
        SetAudio $id $true
    }
}
