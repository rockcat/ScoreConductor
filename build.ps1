<#
.SYNOPSIS
  Compile ScoreConductor, and optionally upload it and open the serial monitor.
.EXAMPLE
  .\build.ps1                     Compile only
.EXAMPLE
  .\build.ps1 -Upload             Compile, then upload (finds the port itself)
.EXAMPLE
  .\build.ps1 -Upload -Monitor    Compile, upload, then show serial output (Ctrl+C to exit)
.EXAMPLE
  .\build.ps1 -Upload -Port COM5  Use a specific port
.EXAMPLE
  .\build.ps1 -Jobs 1 -Detailed   Compile one file at a time, showing every command
#>
param(
  [switch]$Upload,
  [switch]$Monitor,
  [switch]$ListPorts,
  [switch]$Detailed,
  [string]$Port,
  [int]$Jobs = 0,  # 0 = use all CPU cores
  [string]$Board = 'esp32:esp32:lilygo_t_display_s3',
  [string]$BuildPath = "$env:LOCALAPPDATA\ScoreConductor-build"
)

$ErrorActionPreference = 'Stop'
$cli = "$env:LOCALAPPDATA\Programs\Arduino IDE\resources\app\lib\backend\resources\arduino-cli.exe"
$config = "$env:USERPROFILE\.arduinoIDE\arduino-cli.yaml"
$sketch = $PSScriptRoot

foreach ($path in $cli, $config) {
  if (-not (Test-Path $path)) { throw "Not found: $path" }
}

function Invoke-Cli([string[]]$Arguments) {
  & $cli @Arguments --config-file $config
  if ($LASTEXITCODE -ne 0) {
    Write-Host "arduino-cli $($Arguments[0]) failed" -ForegroundColor Red
    exit $LASTEXITCODE
  }
}

# Shorten arduino-cli's verbose output to one timed line per step
function Format-Progress([string]$Line, [TimeSpan]$Elapsed) {
  if (-not $Line.Trim() -or $Line -match '^cmd /c') { return }
  $text = $Line
  if ($Line -match '^"?[^"]*xtensa-esp[^"\s]*-(g\+\+|gcc|ar|gcc-ar)(\.exe)?"?\s') {
    $source = [regex]::Matches($Line, '[^\\/"\s]+\.(cpp|c|S|merged)(?="|\s|$)') | Select-Object -Last 1
    if (-not $source) { return }
    $text = "  $($source.Value)"
  }
  '[{0:mm\:ss}] {1}' -f $Elapsed, $text
}

# Use the only connected USB serial port, or ask for -Port if that is ambiguous
function Find-BoardPort {
  $json = (Invoke-Cli @('board', 'list', '--format', 'json')) -join "`n"
  $ports = @(($json | ConvertFrom-Json).detected_ports |
    Where-Object { $_.port.protocol -eq 'serial' -and $_.port.properties.vid } |
    ForEach-Object { $_.port.address })
  if ($ports.Count -eq 0) { throw 'No USB board found. Check the cable, or use -Port COMx.' }
  if ($ports.Count -gt 1) { throw "Several ports found ($($ports -join ', ')). Choose one with -Port." }
  $ports[0]
}

if ($ListPorts) {
  Invoke-Cli @('board', 'list')
  exit 0
}

# -Monitor on its own just opens the monitor, without compiling
if ($Upload -or -not $Monitor) {
  $compileArgs = @('compile', '-v', '-b', $Board, '--build-path', $BuildPath, '--jobs', "$Jobs", $sketch)
  $timer = [Diagnostics.Stopwatch]::StartNew()
  Write-Host "Compiling $sketch" -ForegroundColor Cyan
  if ($Detailed) {
    Invoke-Cli $compileArgs
  } else {
    Invoke-Cli $compileArgs | ForEach-Object { Format-Progress $_ $timer.Elapsed }
  }
  Write-Host ('Compiled OK in {0:mm\:ss}' -f $timer.Elapsed) -ForegroundColor Green
}

if (($Upload -or $Monitor) -and -not $Port) { $Port = Find-BoardPort }

if ($Upload) {
  Write-Host "Uploading to $Port" -ForegroundColor Cyan
  Invoke-Cli @('upload', '-b', $Board, '-p', $Port, '--input-dir', $BuildPath, $sketch)
  Write-Host 'Uploaded OK' -ForegroundColor Green
}

if ($Monitor) {
  if ($Upload) { Start-Sleep -Seconds 2 }  # Let the board restart and its USB port reappear
  Invoke-Cli @('monitor', '-p', $Port, '--config', 'baudrate=115200')
}
