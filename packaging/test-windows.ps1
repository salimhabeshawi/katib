# Tries the packages on Windows: the tests, how fast it starts, installing and removing.
# Usage: test-windows.ps1 PACKAGES_FOLDER TESTS_FOLDER
param([string]$Packages, [string]$Tests)
$ErrorActionPreference = 'Stop'
$source = (Resolve-Path "$PSScriptRoot/..").Path
$failed = $false

# Runs a program and returns its exit code; what it prints goes to a file.
function Run($Program, $Arguments, $Output) {
  $options = @{ FilePath = $Program; PassThru = $true; RedirectStandardOutput = $Output }
  if ($Arguments) { $options.ArgumentList = $Arguments }
  $p = Start-Process @options
  $null = $p.Handle
  if (-not $p.WaitForExit(180000)) { $p.Kill(); return -1 }
  return $p.ExitCode
}

$env:QT_QPA_PLATFORM = 'offscreen'
$env:KATIB_SOURCE = $source
foreach ($t in Get-ChildItem "$Tests/test_*.exe") {
  Remove-Item out.txt -ErrorAction Ignore
  $code = Run $t.FullName @('-o', 'out.txt,txt') 'other.txt'
  $text = Get-Content out.txt -Encoding utf8
  Write-Host "$($t.BaseName): exit $code, $(($text | Select-String 'passed').Line)"
  if ($code -ne 0) { $failed = $true; $text | Select-String -Context 0,4 '^FAIL|^QFATAL' | Out-Host }
}
Remove-Item Env:QT_QPA_PLATFORM

"# مرحبا`n`nHello, **world**" | Set-Content a.md -Encoding utf8
$setup = (Get-Item "$Packages/Katib-setup.exe").FullName
if ((Start-Process $setup '/S' -Wait -PassThru).ExitCode -ne 0) { throw 'The installer failed' }
$installed = "$env:LOCALAPPDATA/Programs/Katib/katib.exe"
foreach ($program in $installed, (Get-Item "$Packages/Katib-portable.exe").FullName) {
  $best = 1..5 | ForEach-Object {
    if ((Run $program @('--startup-time', 'a.md') 'out.txt') -ne 0) { throw "$program failed" }
    [int]((Get-Content out.txt) -replace '\D')
  } | Sort-Object | Select-Object -First 1
  Write-Host "$program starts in $best ms"
  if ($best -gt 1000 -or $best -le 0) { $failed = $true }
}
# What it looks like, to be looked at by a person.
$p = Start-Process $installed 'a.md' -PassThru
Start-Sleep 6
Add-Type -AssemblyName System.Windows.Forms, System.Drawing
$area = [System.Windows.Forms.Screen]::PrimaryScreen.Bounds
$picture = New-Object System.Drawing.Bitmap $area.Width, $area.Height
[System.Drawing.Graphics]::FromImage($picture).CopyFromScreen($area.Location, [System.Drawing.Point]::Empty, $area.Size)
$picture.Save("$PWD/window.png")
$p.Kill(); $p.WaitForExit()

Start-Process "$env:LOCALAPPDATA/Programs/Katib/uninstall.exe" '/S' -Wait
for ($i = 0; $i -lt 20 -and (Test-Path $installed); $i++) { Start-Sleep 1 }
if (Test-Path "$env:LOCALAPPDATA/Programs/Katib") { throw 'Files are left after removing' }
if ($failed) { exit 1 }
