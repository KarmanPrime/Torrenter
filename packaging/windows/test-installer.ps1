$ErrorActionPreference='Continue'
$setup='C:\Users\Scott\Desktop\Torrenter\dist-installer\Torrenter-0.1.0-Setup.exe'
$dir=Join-Path $env:TEMP 'torrenter-inst-qa'
$prof=Join-Path $env:TEMP 'torrenter-inst-qa-profile'
$expectedTitle='Torrenter v0.1.0'

$live=@(Get-CimInstance Win32_Process -Filter "Name='torrenter.exe'" | Where-Object { $_.CommandLine -notmatch '--profile=' })
if($live){
  "FAIL: Scott's torrenter is running (PID $($live.ProcessId -join ',')); will not kill it or test the installer"
  exit 1
}
if(-not (Test-Path $setup)){ "FAIL: missing installer $setup"; exit 1 }

# Stop leftover QA torrenter only (temp profile or this test dir)
Get-CimInstance Win32_Process -Filter "Name='torrenter.exe'" | Where-Object {
  $_.CommandLine -match [regex]::Escape($prof) -or $_.CommandLine -match [regex]::Escape($dir)
} | ForEach-Object { Stop-Process -Id $_.ProcessId -Force -ErrorAction SilentlyContinue }
Start-Sleep 1

if(Test-Path $dir){ Remove-Item $dir -Recurse -Force -ErrorAction SilentlyContinue }
if(Test-Path $prof){ Remove-Item $prof -Recurse -Force -ErrorAction SilentlyContinue }
New-Item -ItemType Directory -Force $dir | Out-Null

Write-Host "Installing silently to $dir"
$inst=Start-Process -FilePath $setup -ArgumentList @('/VERYSILENT','/CURRENTUSER',"/DIR=$dir",'/NOICONS','/TASKS=','/NORESTART','/SUPPRESSMSGBOXES') -Wait -PassThru -WindowStyle Hidden
"INSTALL_EXIT=$($inst.ExitCode)"
if($inst.ExitCode -ne 0){ "FAIL: installer exit $($inst.ExitCode)"; exit 1 }
$exe=Join-Path $dir 'torrenter.exe'
if(-not (Test-Path $exe)){ "FAIL: installed torrenter.exe not found in $dir"; Get-ChildItem $dir | Select-Object -First 20 Name; exit 1 }

# Clean PATH: no MSYS2, no source build dir
$clean=($env:PATH -split ';' | Where-Object { $_ -and ($_ -notmatch '(?i)msys64|\\Torrenter\\torrenter\\build') }) -join ';'
$oldPath=$env:PATH
$env:PATH=$clean
foreach($v in @('QT_PLUGIN_PATH','QML2_IMPORT_PATH','QTDIR','QMAKE')){ Remove-Item "Env:$v" -ErrorAction SilentlyContinue }

Add-Type -Namespace Q -Name U -MemberDefinition '[DllImport("user32.dll")]public static extern bool SetWindowPos(IntPtr h,IntPtr a,int x,int y,int cx,int cy,uint f);' -ErrorAction SilentlyContinue

$before=@()
Get-Process torrenter -ErrorAction SilentlyContinue | ForEach-Object { $before += $_.Id }
$cmd="`"$exe`" --profile=`"$prof`" --confirm-legal-notice"
(New-Object -ComObject WScript.Shell).Run($cmd,4,$false)|Out-Null
$qaPid=$null; $title=$null
for($i=0;$i -lt 900;$i++){
  Start-Sleep -Milliseconds 100
  $w=Get-Process torrenter -ErrorAction SilentlyContinue | Where-Object { $_.MainWindowHandle -ne 0 -and $before -notcontains $_.Id } | Select-Object -First 1
  if($w){
    [Q.U]::SetWindowPos($w.MainWindowHandle,[IntPtr]1,0,0,0,0,0x0013)|Out-Null
    $qaPid=$w.Id
    $title=$w.MainWindowTitle
    break
  }
}
$env:PATH=$oldPath
"TITLE=$title"
"PID=$qaPid"
"PATH_CLEAN=yes"

# Quit only the QA process (CloseToTray may leave a tray icon)
if($qaPid){
  $proc=Get-Process -Id $qaPid -ErrorAction SilentlyContinue
  if($proc){ $proc.CloseMainWindow() | Out-Null }
  $deadline=(Get-Date).AddSeconds(8)
  do { if(-not (Get-Process -Id $qaPid -ErrorAction SilentlyContinue)){ break }; Start-Sleep -Milliseconds 250 } while((Get-Date) -lt $deadline)
  if(Get-Process -Id $qaPid -ErrorAction SilentlyContinue){ Stop-Process -Id $qaPid -Force -ErrorAction SilentlyContinue }
  Start-Sleep 1
}

$unins=Get-ChildItem $dir -Filter 'unins*.exe' | Select-Object -First 1
if($unins){
  Write-Host "Uninstalling silently $($unins.FullName)"
  $u=Start-Process -FilePath $unins.FullName -ArgumentList @('/VERYSILENT','/NORESTART','/SUPPRESSMSGBOXES') -Wait -PassThru -WindowStyle Hidden
  "UNINSTALL_EXIT=$($u.ExitCode)"
} else {
  "WARN: uninstaller not found; removing $dir"
  Remove-Item $dir -Recurse -Force -ErrorAction SilentlyContinue
  "UNINSTALL_EXIT=missing"
}
Start-Sleep 1
Remove-Item $prof -Recurse -Force -ErrorAction SilentlyContinue
if(Test-Path $dir){ Remove-Item $dir -Recurse -Force -ErrorAction SilentlyContinue }

if($title -eq $expectedTitle){ "OK: clean-PATH test passed (TITLE=$title)" } else { "FAIL: expected TITLE=$expectedTitle, got TITLE=$title"; exit 1 }
