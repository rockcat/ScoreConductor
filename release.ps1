<#
.SYNOPSIS
  Compile ScoreConductor and publish the binary as a GitHub release.
.DESCRIPTION
  The version comes from version.h. Change it there, commit, merge into main and push first.
.EXAMPLE
  .\release.ps1 -Notes "Phones now play in time with each other"
.EXAMPLE
  .\release.ps1 -DryRun    Check and compile, but publish nothing
#>
param(
  [string]$Notes,   # Left out: GitHub lists the changes itself
  [switch]$DryRun
)

$ErrorActionPreference = 'Stop'
$buildPath = "$env:LOCALAPPDATA\ScoreConductor-build"

function Assert-LastExit([string]$Step) {
  if ($LASTEXITCODE -ne 0) { throw "$Step failed" }
}

Set-Location $PSScriptRoot
if ((Get-Content version.h -Raw) -notmatch 'APP_VERSION "(\d+\.\d+\.\d+)"') { throw 'No version found in version.h' }
$tag = "v$($Matches[1])"

# Release only what is on GitHub, so the binary always matches its source
git fetch --quiet --tags origin
Assert-LastExit 'git fetch'
$problems = @()
if (git status --porcelain) { $problems += 'there are uncommitted changes' }
if ((git rev-parse HEAD) -ne (git rev-parse origin/main)) { $problems += 'this is not the latest main on GitHub' }
if (git tag --list $tag) { $problems += "$tag is already released, so change version.h" }
if ($problems) {
  $message = "Not ready to release ${tag}: $($problems -join '; ')"
  if (-not $DryRun) { throw $message }
  Write-Warning $message
}

& powershell -ExecutionPolicy Bypass -File .\build.ps1 -BuildPath $buildPath
Assert-LastExit 'Compile'

$binary = Join-Path $buildPath "ScoreConductor-$tag.bin"
Copy-Item (Join-Path $buildPath 'ScoreConductor.ino.merged.bin') $binary
if ($DryRun) {
  Write-Host "Dry run: would release $binary as $tag" -ForegroundColor Yellow
  exit 0
}

$notesArgs = if ($Notes) { @('--notes', $Notes) } else { @('--generate-notes') }
gh release create $tag $binary --repo rockcat/ScoreConductor --target (git rev-parse HEAD) --title "ScoreConductor $tag" @notesArgs
Assert-LastExit 'gh release create'
Write-Host "Released $tag" -ForegroundColor Green
