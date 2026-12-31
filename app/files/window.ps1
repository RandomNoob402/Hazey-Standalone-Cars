# The window of Hazey Standalone Loader. What it looks like is in window.xaml and card.xaml, all work on files is done in loader.ps1.
Add-Type -AssemblyName PresentationFramework,PresentationCore,WindowsBase,System.Windows.Forms

# Reads the look of the window from a file.
function Xaml($n) {
    [Windows.Markup.XamlReader]::Parse([IO.File]::ReadAllText((Join-Path $here $n)))
}

$w=Xaml 'window.xaml'
foreach($n in 'Root','Dot','Status','AllOff','Add','Banner','BannerTitle','BannerText','BannerBtn','Scroll','Cars','Empty','EmptyTitle','EmptyText','EmptyBtn','Folder','FolderText','More','Drop','Toast','ToastText','Ask','AskTitle','AskText','AskNo','AskYes') {
    Set-Variable "ui$n" $w.FindName($n) -Scope Script
}

$script:Check=$null
$script:Result=$null
$script:Dirty=$false
$script:Running=$false
$script:Cards=@{}
$script:Yes=$null
$script:BannerDo=$null
$script:Back=$null

function Color($k){ $w.FindResource($k) }

# Shows or hides a part of the window.
function Show($e,[bool]$on) {
    $e.Visibility=if($on){'Visible'} else{'Collapsed'}
}

# Slowly shows or hides something.
function Fade($e,$to,$ms) {
    $e.BeginAnimation([Windows.UIElement]::OpacityProperty,(New-Object Windows.Media.Animation.DoubleAnimation($to,(New-Object Windows.Duration([TimeSpan]::FromMilliseconds($ms))))))
}

# A short message at the bottom.
function Toast($t) {
    $uiToastText.Text=$t
    Fade $uiToast 1 140
    $toastEnd.Stop()
    $toastEnd.Start()
}

$toastEnd=New-Object Windows.Threading.DispatcherTimer -Property @{
    Interval=[TimeSpan]::FromSeconds(3)
}

$toastEnd.Add_Tick({ $toastEnd.Stop(); Fade $uiToast 0 300 })
# one question or message at a time, inside the window
function Ask($title,$text,$yes,$do,[bool]$danger=$false) {
    $script:Yes=$do
    $script:Back=[Windows.Input.Keyboard]::FocusedElement
    $uiAskTitle.Text=$title
    $uiAskText.Text=$text
    $uiAskYes.Content=$yes
    Show $uiAskNo ([bool]$do)
    $uiAskYes.Background=New-Object Windows.Media.SolidColorBrush ([Windows.Media.ColorConverter]::ConvertFromString($(if($danger) {
        '#C93B4B'
    } else{'#2F6FED'})))
    $uiAsk.Opacity=0
    Show $uiAsk $true
    Fade $uiAsk 1 130
    $null=$(if($do){$uiAskNo} else{$uiAskYes}).Focus()
}

# Closes the question and goes back to where you were.
function CloseAsk {
    Show $uiAsk $false
    if($script:Back){ $null=$script:Back.Focus() }
}

$uiAskNo.Add_Click({ CloseAsk })
$uiAskYes.Add_Click({
    $d=$script:Yes
    $script:Yes=$null
    CloseAsk
    if($d){ Try-Do $d }
})
$w.Add_PreviewKeyDown({
    if($_.Key -eq 'Escape' -and $uiAsk.Visibility -eq 'Visible'){ $_.Handled=$true; CloseAsk }
})

# Does something, draws the window again, and shows what went wrong if it failed.
function Try-Do($do) {
    [Windows.Input.Mouse]::OverrideCursor='Wait'
    $e=$null
    try{ & $do } catch{ $e=Friendly $_ }
    [Windows.Input.Mouse]::OverrideCursor=$null
    try{ Refresh } catch{}
    Draw
    if($e){ Ask 'That did not work' $e 'OK' $null }
}

# ---- the check runs in the background after every change
# Starts the check if a car is on.
function RunCheck {
    if(!$script:Mods -or (GameRuns)){ return }
    if($script:Check){ $script:Dirty=$true; return }
    if(@($script:Cars | Where-Object On)) {
        try{ $script:Check=StartCheck } catch {
            $script:Result=[pscustomobject]@{
                Ok=$false
                NoGame=$false
                Text="hazeybuild.exe could not be started. A virus scanner may have stopped it. $(Friendly $_)"
                Cars=@{}
            }
        }
    } else{ $script:Result=$null }
}

function Look {
    # the timer: is the game open, is the check ready
    $r=GameRuns
    $draw=$r -ne $script:Running
    $script:Running=$r
    if($script:Check -and $script:Check.Process.HasExited) {
        $k=$script:Check
        $script:Check=$null
        try{ $script:Result=EndCheck $k } catch {
            $script:Result=[pscustomobject]@{
                Ok=$false
                NoGame=$false
                Text=(Friendly $_)
                Cars=@{}
            }
        }
        if($script:Dirty){ $script:Dirty=$false; RunCheck }
        $draw=$true
    }
    if($draw){ Draw }
}

$timer=New-Object Windows.Threading.DispatcherTimer -Property @{
    Interval=[TimeSpan]::FromMilliseconds(700)
}

$timer.Add_Tick({ Look })

# ---- drawing
# Loads a photo.
function Picture($f) {
    $m=New-Object IO.MemoryStream(,[IO.File]::ReadAllBytes($f))
    $i=New-Object Windows.Media.Imaging.BitmapImage
    $i.BeginInit()
    $i.CacheOption='OnLoad'
    $i.DecodePixelWidth=880
    $i.StreamSource=$m
    $i.EndInit()
    $i.Freeze()
    New-Object Windows.Media.ImageBrush -Property @{ImageSource=$i;Stretch='UniformToFill'}
}

# Makes the card of one car: photo, switch and buttons.
function NewCard($c) {
    $e=Xaml 'card.xaml'
    $o=@{Root=$e;Off=$false}
    foreach($n in 'Photo','NoPhoto','Name','Sub','Switch','State','Copy','Menu','Audio') {
        $o[$n]=$e.FindName($n)
    }
    $o.Switch.Style=Color 'Switch'
    $o.Copy.Style=Color 'Small'
    $o.Menu.Style=Color 'Small'
    foreach($n in 'Switch','Copy','Menu','Audio'){ $o[$n].Tag=$c.Id }
    if($c.Picture) {
        try{ $o.Photo.Background=Picture $c.Picture } catch{ Show $o.NoPhoto $true }
    } else{ Show $o.NoPhoto $true }
    $o.Switch.Add_Checked({
        if(!$script:Drawing){ Toggle $this.Tag $true }
    })
    $o.Switch.Add_Unchecked({
        if(!$script:Drawing){ Toggle $this.Tag $false }
    })
    $o.Audio.Add_Click({
        $script:AudioPick=$this.Tag
        $script:AudioValue=[bool]$this.IsChecked
        Try-Do {ChooseAudio $script:AudioPick $script:AudioValue}
    })
    $o.Copy.Add_Click({
        $x=GetCar $this.Tag
        try{ [Windows.Clipboard]::SetText($x.Model); Toast "Copied: $($x.Model)" } catch {
            Toast $x.Model
        }
    })
    $m=New-Object Windows.Controls.ContextMenu -Property @{
        Placement='Bottom'
        PlacementTarget=$o.Menu
    }
    foreach($i in @('Credits',{
        $x=GetCar $this.Tag
        Ask $x.Name $(if($x.Info){[IO.File]::ReadAllText($x.Info).Trim()} else {
            'There are no credits in this car.'
        }) 'Close' $null
    }),@('Open folder',{ Start-Process explorer.exe "`"$((GetCar $this.Tag).Dir)`"" }),@('Remove car...',{
        $script:Pick=$this.Tag
        $x=GetCar $script:Pick
        Ask "Remove the $($x.Name)?" "The car goes to the recycle bin.`n`nDo you own this car in the game? Sell it there and save first. A save with a car that is gone can end on a black screen." 'Remove car' {
            RemoveCar $script:Pick
            Toast 'Car removed'
            RunCheck
        } $true
    })) {
        $k=New-Object Windows.Controls.MenuItem -Property @{Header=$i[0];Tag=$c.Id}
        $k.Add_Click($i[1])
        $null=$m.Items.Add($k)
    }
    $o.Menu.ContextMenu=$m
    $o.Menu.Add_Click({ $this.ContextMenu.IsOpen=$true })
    $o
}

# Puts the current state in the window: texts, colours, and the one message that matters most.
function Draw {
    $script:ViseIssue=if($script:Base -and ($script:Cars|Where-Object HasAudio)){ViseProblem}else{''}
    $n=@($script:Cars | Where-Object On).Count
    $busy=[bool]$script:Check
    $r=$script:Result
    $other=@(OtherLoaders)
    $lock=$script:Running -or !$script:Mods
    $key=($script:Cars | ForEach-Object { "$($_.Id)|$($_.Name)|$($_.Version)|$($_.Picture)" }) -join ';'
    if($key -ne $script:Key) {
        $script:Key=$key
        $script:Cards=@{}
        $uiCars.Children.Clear()
        foreach($c in $script:Cars) {
            $o=NewCard $c
            $script:Cards[$c.Id]=$o
            $null=$uiCars.Children.Add($o.Root)
        }
        Fit
    }
    foreach($c in $script:Cars) {
        $o=$script:Cards[$c.Id]
        $o.Name.Text=$c.Name
        $o.Sub.Text=(@($c.Sub,$(if($c.Donor){"drives like the $($c.Donor)"}),$(if($c.Version) {
            "version $($c.Version)"
        })) | Where-Object { $_ }) -join '  |  '
        $script:Drawing=$true
        $o.Switch.IsChecked=$c.On
        $o.Audio.IsChecked=$c.AudioWanted
        $o.Audio.IsEnabled=!$lock -and $c.HasAudio
        $o.Audio.ToolTip=$c.AudioNote
        $o.Audio.Opacity=if($o.Audio.IsEnabled){1.0}else{0.52}
        $o.Audio.Content=if(!$c.HasAudio){'Custom sound (not included)'}else{'Custom sound'}
        $script:Drawing=$false
        $o.Switch.IsEnabled=!$lock -and (!$c.Broken -or $c.On)
        [Windows.Automation.AutomationProperties]::SetName($o.Switch,"$($c.Name), on or off")
        [Windows.Automation.AutomationProperties]::SetName($o.Copy,"Copy spawn code of $($c.Name)")
        [Windows.Automation.AutomationProperties]::SetName($o.Menu,"More for $($c.Name)")
        $s=if($c.Broken){ $c.Broken,'Bad' } elseif(!$c.On){ 'Off','Soft' } elseif($other) {
            'Waiting: another car loader is in the way','Warn'
        } elseif($busy){ 'Getting ready for the game...','Soft' } elseif($r -and $r.Cars.ContainsKey($c.Id)) {
            $r.Cars[$c.Id],$(if($r.Ok){'Warn'} else{'Bad'})
        } elseif($r -and !$r.Ok){ 'On, but not ready yet. See the message above.','Warn' } elseif($r) {
            'On and ready to spawn','Good'
        } else{ 'On','Good' }
        $o.State.Text=$s[0]
        if($c.AudioWanted -and $c.On -and ($script:ViseIssue -or !$c.AudioOn)){
            $reason=if($script:ViseIssue){$script:ViseIssue}else{'Reopen the loader with the game closed.'}
            $o.State.Text+=" - Sound pending. $reason"
        }
        $o.State.Foreground=Color $s[1]
        Show $o.Copy ([bool]$c.Model)
        $o.Copy.ToolTip="For Menyoo and other trainers: $($c.Model)"
        Fade $o.Photo $(if($c.On){1} else{0.42}) 180
        $o.Menu.ContextMenu.Items[2].IsEnabled=!$lock
    }
    # the one thing that needs attention first
    $b=$null
    if($script:Running) {
        $b=@('The game or launcher is open','Close it to turn cars on or off. This page unlocks by itself.',$null,$null)
    }
    elseif($other) {
        $b=@("Another car loader is on: $($other -join ', ')",'Two loaders do not work together. Turn that one off here. Its cars can stay, this app loads them too.','Turn it off',{
            OtherOff
            Toast 'Other loader is off'
            RunCheck
        })
    }
    elseif($n -and $r -and $r.NoGame) {
        $b=@('Where is your game?','Pick the folder with game_scarlett_master.exe in it. You only do this once.','Pick game folder',{
            PickGame
        })
    }
    elseif($n -and $r -and !$r.Ok) {
        $b=@('The cars could not be made ready',$r.Text,'Try again',{
            $script:Result=$null
            if(@($script:Cars | Where-Object On)){ PutLoader }
            RunCheck
        })
    }
    elseif($n -and $script:Last) {
        $b=@('Last time the cars did not get into the game',"$($script:Last)`nStill stuck? Copy the report and send it to me.",'Copy report',{
            [Windows.Clipboard]::SetText((Report))
            Toast 'Report copied. Paste it in your message.'
        })
    }
    elseif($script:Notes) {
        $b=@('A zip in the "cars" folder was skipped',($script:Notes -join "`n"),'OK',{
            $script:Notes=@()
        })
    }
    if($b) {
        $uiBannerTitle.Text=$b[0]
        $uiBannerText.Text=$b[1]
        $script:BannerDo=$b[3]
        $uiBannerBtn.Content=$b[2]
        Show $uiBannerBtn ([bool]$b[2])
    }
    Show $uiBanner ([bool]$b)
    $none=!$script:Mods -or !$script:Cars
    Show $uiEmpty $none
    Show $uiScroll (!$none)
    if(!$script:Mods) {
        $uiEmptyTitle.Text='First, find your launcher'
        $uiEmptyText.Text='Pick the launcher folder containing bin-test, larp.exe or vodka.exe. The cars go in its "mods" folder. The files of the game are not changed.'
        $uiEmptyBtn.Content='Pick launcher folder'
    }
    elseif(!$script:Cars) {
        $uiEmptyTitle.Text='Add your first car'
        $uiEmptyText.Text='Drag a car zip into this window, or pick it. No need to unzip.'
        $uiEmptyBtn.Content='Add car'
    }
    $t=if(!$script:Mods){ 'Not set up yet','Soft' } elseif($busy) {
        'Getting your cars ready...','Warn'
    } elseif($n -and $b){ 'Needs your attention','Warn' } elseif($n) {
        "$n of $($script:Cars.Count) on. You can start the game.",'Good'
    } elseif($script:Cars){ 'All cars are off','Soft' } else{ 'No cars yet','Soft' }
    if($script:Running){ $t='Game is open','Warn' }
    $uiStatus.Text=$t[0]
    $uiDot.Fill=Color $t[1]
    Show $uiAllOff ($n -gt 0)
    $uiAllOff.IsEnabled=!$lock
    Show $uiAdd (!$none)
    $uiAdd.IsEnabled=!$lock
    $uiEmptyBtn.IsEnabled=!$script:Running
    $uiFolderText.Text=if($script:Mods) {
        "Launcher: $(if($Scene){'C:\Games\LARP'}else{$script:Base})"
    } else{ 'No launcher folder yet' }
    $uiFolder.IsEnabled=!$script:Running
}

# How many cards fit next to each other?
function Fit {
    $a=$uiScroll.ActualWidth-28-12
    if($a -lt 200){ return }
    $k=[Math]::Max(1,[Math]::Min(4,[Math]::Floor($a/390)))
    $x=[Math]::Floor($a/$k)-16
    foreach($o in $script:Cards.Values) {
        $o.Root.Width=$x
        $o.Photo.Height=[Math]::Floor($x*$(if($k -eq 1){0.44} else{0.52}))
    }
}

$uiScroll.Add_SizeChanged({ Fit })

# ---- what the buttons do
# The switch of a car. Turning off asks first.
function Toggle($id,[bool]$on) {
    $script:Pick=$id
    $c=GetCar $id
    if($on) {
        Try-Do { TurnOn $script:Pick; RunCheck }
    }
    else {
        $script:Drawing=$true
        $script:Cards[$id].Switch.IsChecked=$true
        $script:Drawing=$false
        Ask "Turn the $($c.Name) off?" "Do you own this car in the game? Sell it there and save first, or leave it on. A save with a car that is gone can end on a black screen.`n`nOnly spawned it with a trainer? Then you can turn it off." 'Turn off' {
            TurnOff $script:Pick
            RunCheck
        }
    }
}

# The folder window of Windows.
function PickFolder($t) {
    $d=New-Object Windows.Forms.FolderBrowserDialog -Property @{
        Description=$t
        ShowNewFolderButton=$false
    }
    if($d.ShowDialog() -eq 'OK'){ $d.SelectedPath }
}

# Pick the launcher folder.
function PickLauncher {
    $p=PickFolder 'Pick your launcher folder (the one with larp.exe or vodka.exe in it)'
    if($p) {
        $script:New=$p
        Try-Do { SetLauncher $script:New; Start-Up }
    }
}

# Pick the game folder.
function PickGame {
    $p=PickFolder 'Pick the game folder (the one with game_scarlett_master.exe in it)'
    if($p){ SetGame $p; RunCheck }
}

# Adds zips and turns new cars on.
function AddFiles($l) {
    $script:New=@($l)
    Try-Do {
        $d=@()
        $bad=@()
        foreach($f in $script:New) {
            try {
                foreach($x in AddCar $f) {
                    $d+=$x
                    if(!$x.Updated){ TurnOn $x.Id }
                }
            } catch{ $bad+="$(Split-Path $f -Leaf): $(Friendly $_)" }
        }
        $script:Key=''
        RunCheck
        if($d.Count -eq 1){ Toast "$($d[0].Name) $(if($d[0].Updated){'updated'}else{'added'})" } elseif($d) {
            Toast "$($d.Count) cars added"
        }
        if($bad){ throw ($bad -join "`n`n") }
    }
}

# Pick car zips.
function PickCars {
    $d=New-Object Windows.Forms.OpenFileDialog -Property @{
        Title='Pick one or more car zips'
        Multiselect=$true
        Filter='Car zip (*.zip)|*.zip'
    }
    if($d.ShowDialog() -eq 'OK'){ AddFiles $d.FileNames }
}

# What happens when the app opens.
function Start-Up {
    $script:Result=$null
    Refresh
    ImportFolder
    Refresh
    UpdateLoader
    if(!(GameRuns)){
        foreach($car in @($script:Cars|Where-Object {$_.On -and $_.AudioWanted -and !$_.AudioOn})){
            try{EnablePack $car.Id}catch{$script:Notes+="Sound $($car.Id) - $(Friendly $_)"}
        }
        Refresh
    }
    $script:Last=LastProblem
    RunCheck
}

$uiBannerBtn.Add_Click({
    if($script:BannerDo){ Try-Do $script:BannerDo }
})
$uiAdd.Add_Click({ PickCars })
$uiFolder.Add_Click({ PickLauncher })
$uiEmptyBtn.Add_Click({
    if($script:Mods){ PickCars } else{ PickLauncher }
})
$uiAllOff.Add_Click({
    Ask 'Turn all cars off?' "Do you own one of these cars in the game? Sell it there and save first, or leave it on. A save with a car that is gone can end on a black screen." 'Turn all off' {
        foreach($c in @($script:Cars | Where-Object On)){ TurnOff $c.Id }
        RunCheck
    }
})
$menu=New-Object Windows.Controls.ContextMenu -Property @{Placement='Top';PlacementTarget=$uiMore}
foreach($i in @('Copy report for help',{
    Try-Do {
        [Windows.Clipboard]::SetText((Report))
        Toast 'Report copied. Paste it in your message.'
    }
}),@('Check cars again',{
    Try-Do { $script:Result=$null; RunCheck }
}),@('Open mods folder',{
    if($script:Mods -and (Exists $script:Mods)){ Start-Process explorer.exe "`"$($script:Mods)`"" }
}),@('Pick game folder...',{
    Try-Do { PickGame }
}),@('How do I spawn a car?',{
    Ask 'Spawn a car' "VISE Menu: the vehicle spawner has a block INSTALLED ADD-ONS at the top. Not there? Click Refresh Installed Add-ons.`n`nViceMenu (ViceHook 0.35 or newer): Spawn, Vehicles, Add-on cars.`n`nMenyoo: run the script hazey_ + the name of the car, in its list of scripts.`n`nOther trainers: click `"Copy spawn code`" on the car and paste it where you type a vehicle.`n`nCars use the donor sound unless Custom sound is checked." 'Close' $null
}),@('Remove the loader...',{
    Ask 'Remove the loader?' 'This takes hazeyloader out of your launcher. Turn all cars off first. The cars stay in the mods folder, but they no longer load.' 'Remove loader' {
        RemoveLoader
        Toast 'Loader removed'
    } $true
}),@('Read the code on GitHub',{
    Start-Process 'https://github.com/RandomNoob402/Hazey-Standalone-Cars'
})) {
    $k=New-Object Windows.Controls.MenuItem -Property @{Header=$i[0]}
    $k.Add_Click($i[1])
    $null=$menu.Items.Add($k)
}

$uiMore.ContextMenu=$menu
$uiMore.Add_Click({
    $on=[bool]$script:Mods
    foreach($i in 0,1,2,3,5){ $menu.Items[$i].IsEnabled=$on -and ($i -in 0,2 -or !$script:Running) }
    $menu.IsOpen=$true
})
$w.Add_DragEnter({
    if($_.Data.GetDataPresent('FileDrop') -and $script:Mods -and !$script:Running) {
        Show $uiDrop $true
    }
})
$w.Add_DragLeave({ Show $uiDrop $false })
$w.Add_DragOver({
    $_.Effects=if($_.Data.GetDataPresent('FileDrop') -and $script:Mods -and !$script:Running) {
        'Copy'
    } else{'None'}
    $_.Handled=$true
})
$w.Add_Drop({
    Show $uiDrop $false
    if($_.Data.GetDataPresent('FileDrop') -and $script:Mods -and !$script:Running) {
        AddFiles $_.Data.GetData('FileDrop')
    }
})
$w.Add_SourceInitialized({
    try {
        Add-Type -Namespace Hazey -Name Dwm -MemberDefinition '[DllImport("dwmapi.dll")] public static extern int DwmSetWindowAttribute(System.IntPtr h,int a,ref int v,int s);'
        $v=1
        $null=[Hazey.Dwm]::DwmSetWindowAttribute((New-Object Windows.Interop.WindowInteropHelper $w).Handle,20,[ref]$v,4)
    } catch{}
})  # dark title bar
$w.Add_ContentRendered({
    if($w.WindowState -eq "Minimized"){ $w.WindowState="Normal" }
    $null=$w.Activate()
    $timer.Start()
})
$w.Add_Closed({ $timer.Stop(); $toastEnd.Stop() })

$script:Running=GameRuns
if($Launcher){ SetLauncher $Launcher $false } else{ StartFolder }
if($script:Mods) {
    Try-Do { Start-Up }
} else{ Draw }
if($Scene){ . (Join-Path $top 'test\scene.ps1') }  # only for tests: makes a picture of the window
$null=$w.ShowDialog()
