$ErrorActionPreference='Stop'
$repo='C:\Users\Scott\Desktop\Torrenter\torrenter'
$exeSrc=Join-Path $repo 'build-auto\torrenter.exe'
$outDir='C:\Users\Scott\Desktop\Torrenter\dist-installer'
$stage=Join-Path $outDir 'payload'
$license=Join-Path $outDir 'LICENSE.txt'
$setupName='Torrenter-0.1.0-Setup'
$version='0.1.0'
$iss=Join-Path $repo 'packaging\windows\torrenter.iss'
if(-not (Test-Path $iss)){ $iss='C:\Users\Scott\Desktop\Torrenter\phases\installer-src\torrenter.iss' }
$icon=Join-Path $repo 'src\icons\qbittorrent.ico'
$iscc=Join-Path $env:LOCALAPPDATA 'Programs\Inno Setup 6\ISCC.exe'
if(-not (Test-Path $iscc)){
  foreach($c in @('C:\Program Files (x86)\Inno Setup 6\ISCC.exe','C:\Program Files\Inno Setup 6\ISCC.exe')){
    if(Test-Path $c){ $iscc=$c; break }
  }
}
if(-not (Test-Path $iscc)){ "FAIL: Inno Setup ISCC.exe not found"; exit 1 }
if(-not (Test-Path $exeSrc)){ "FAIL: missing $exeSrc (build Release first)"; exit 1 }
if(-not (Test-Path $iss)){ "FAIL: missing $iss"; exit 1 }
if(-not (Test-Path $icon)){ "FAIL: missing $icon"; exit 1 }

$env:PATH='C:\msys64\ucrt64\bin;C:\msys64\usr\bin;'+$env:PATH
if(-not (Get-Command windeployqt -ErrorAction SilentlyContinue)){ "FAIL: windeployqt not on PATH"; exit 1 }
if(-not (Get-Command ldd -ErrorAction SilentlyContinue)){ "FAIL: ldd not on PATH"; exit 1 }

New-Item -ItemType Directory -Force $outDir | Out-Null
if(Test-Path $stage){ Remove-Item $stage -Recurse -Force }
New-Item -ItemType Directory -Force $stage | Out-Null
Copy-Item $exeSrc (Join-Path $stage 'torrenter.exe')

$parts=@()
foreach($name in @('COPYING','COPYING.GPLv2','COPYING.GPLv3')){
  $src=Join-Path $repo $name
  if(-not (Test-Path $src)){ "FAIL: missing $src"; exit 1 }
  Copy-Item $src (Join-Path $stage $name)
  $parts += Get-Content $src -Raw
}
$utf8=New-Object System.Text.UTF8Encoding $false
[IO.File]::WriteAllText($license, (($parts -join "`r`n`r`n") -replace "`n","`r`n"), $utf8)

$qtConf=Join-Path $repo 'dist\windows\qt.conf'
if(Test-Path $qtConf){ Copy-Item $qtConf (Join-Path $stage 'qt.conf') }

Write-Host 'Running windeployqt...'
& windeployqt --release --no-system-d3d-compiler (Join-Path $stage 'torrenter.exe')
if($LASTEXITCODE -ne 0){ "FAIL: windeployqt exit $LASTEXITCODE"; exit 1 }

function Convert-LddPath([string]$p){
  $p=$p.Trim()
  if($p -match '^/([a-zA-Z])/(.*)$'){ return ('{0}:\{1}' -f $Matches[1].ToUpper(), ($Matches[2] -replace '/','\')) }
  if($p -match '^/ucrt64/(.*)$'){ return ('C:\msys64\ucrt64\{0}' -f ($Matches[1] -replace '/','\')) }
  if($p -match '^/mingw64/(.*)$'){ return ('C:\msys64\mingw64\{0}' -f ($Matches[1] -replace '/','\')) }
  return $p
}
function Test-SystemDll([string]$p){
  $low=$p.ToLower()
  if($low -match '\\windows\\(system32|syswow64|winsxs)\\'){ return $true }
  if($low -match '\\windows\\sysnative\\'){ return $true }
  return $false
}
function Get-DllDeps([string]$file){
  $out=& ldd $file 2>&1 | Out-String
  $deps=@()
  foreach($line in ($out -split "`n")){
    if($line -notmatch '=>'){ continue }
    $right=($line -split '=>',2)[1].Trim()
    $right=($right -replace '\s*\(0x[0-9a-fA-F]+\)$','').Trim()
    if(-not $right -or $right -eq 'not found'){ continue }
    $deps += (Convert-LddPath $right)
  }
  return $deps
}

Write-Host 'Copying extra ucrt64 / build DLLs...'
$queue=New-Object System.Collections.Generic.Queue[string]
Get-ChildItem $stage -Recurse -Include *.exe,*.dll | ForEach-Object { $queue.Enqueue($_.FullName) }
$seen=@{}
$ucrt='C:\msys64\ucrt64\bin'
while($queue.Count -gt 0){
  $cur=$queue.Dequeue()
  foreach($dep in (Get-DllDeps $cur)){
    $name=[IO.Path]::GetFileName($dep)
    if($seen.ContainsKey($name.ToLower())){ continue }
    if(Test-SystemDll $dep){ $seen[$name.ToLower()]='system'; continue }
    $src=$dep
    if(-not (Test-Path $src)){
      $alt=Join-Path $ucrt $name
      if(Test-Path $alt){ $src=$alt } else { Write-Host "WARN: missing $name"; $seen[$name.ToLower()]='missing'; continue }
    }
    $dest=Join-Path $stage $name
    if(-not (Test-Path $dest)){ Copy-Item $src $dest }
    $seen[$name.ToLower()]='copied'
    $queue.Enqueue($dest)
  }
}

$setup=Join-Path $outDir ($setupName+'.exe')
if(Test-Path $setup){ Remove-Item $setup -Force }
Write-Host "Compiling installer with $iscc ..."
& $iscc /Q `
  /DMyAppVersion=$version `
  "/DPayloadDir=$stage" `
  "/DOutputDir=$outDir" `
  "/DOutputName=$setupName" `
  "/DSetupIcon=$icon" `
  "/DLicenseFilePath=$license" `
  $iss
if($LASTEXITCODE -ne 0){ "FAIL: ISCC exit $LASTEXITCODE"; exit 1 }
if(-not (Test-Path $setup)){ "FAIL: installer not written to $setup"; exit 1 }
$item=Get-Item $setup
"OK: built $($item.FullName) ($([Math]::Round($item.Length/1MB,1)) MB, $($item.Length) bytes)"
