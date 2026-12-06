<#
.SYNOPSIS
    Syncs the zero-copyright Viewtiful Joe WinPort Windows x64 portable release to itch.io via Butler.
.DESCRIPTION
    1. Downloads the latest GitHub Release zip from wwesun2000/ViewtifulJoe-WinPort (or uses -ZipPath).
    2. Extracts to a temporary clean staging directory and runs a strict zero-copyright & clean-config gate.
    3. Pushes the verified clean directory to itch.io using `butler push`.
.EXAMPLE
    .\scripts\sync_itch_io.ps1 -ItchTarget "wwesun2000/viewtiful-joe-winport:windows-x64"
.EXAMPLE
    .\scripts\sync_itch_io.ps1 -ZipPath "dist\ViewtifulJoe_WinPort_v1.0.0_win64.zip" -Version "1.0.0" -DryRun
#>
[CmdletBinding()]
param(
    [string]$Repo = "wwesun2000/ViewtifulJoe-WinPort",
    [string]$ItchTarget = "wwesun2000/viewtiful-joe-winport:windows-x64",
    [string]$Tag = "",
    [string]$ZipPath = "",
    [string]$Version = "",
    [switch]$DryRun
)

$ErrorActionPreference = "Stop"

$workDir = Join-Path ([System.IO.Path]::GetTempPath()) ("vj_itch_sync_" + [Guid]::NewGuid().ToString("N").Substring(0, 8))
$stageDir = Join-Path $workDir "stage"
New-Item -ItemType Directory -Force -Path $workDir, $stageDir | Out-Null

try {
    if ([string]::IsNullOrWhiteSpace($ZipPath)) {
        if (-not (Get-Command gh -ErrorAction SilentlyContinue)) {
            throw "GitHub CLI (gh) not found. Install gh or pass -ZipPath <local_zip>."
        }
        Write-Host "[itch-sync] Downloading portable Windows x64 zip from GitHub ($Repo)..." -ForegroundColor Cyan
        $dlArgs = @("release", "download")
        if (-not [string]::IsNullOrWhiteSpace($Tag)) {
            $dlArgs += $Tag
        }
        $dlArgs += @("--repo", $Repo, "--pattern", "*_win64.zip", "--dir", $workDir)
        & gh @dlArgs
        if ($LASTEXITCODE -ne 0) {
            throw "gh release download failed with exit code $LASTEXITCODE"
        }
        $zips = Get-ChildItem -Path $workDir -Filter "*_win64.zip"
        if (-not $zips -or $zips.Count -eq 0) {
            throw "No *_win64.zip artifact found in GitHub release."
        }
        $ZipPath = $zips[0].FullName
    }

    if (-not (Test-Path $ZipPath)) {
        throw "Release zip not found: $ZipPath"
    }

    Write-Host "[itch-sync] Extracting $ZipPath -> $stageDir" -ForegroundColor Cyan
    Expand-Archive -Path $ZipPath -DestinationPath $stageDir -Force

    # Strict Zero-Copyright & Clean-Config Pre-Flight Gate
    $forbiddenExts = @(
        ".iso", ".gcm", ".ciso", ".gcz", ".rvz", ".nkit", ".dol", ".rel", ".elf",
        ".eff", ".bkr", ".sbb", ".tpl", ".blk", ".pcm", ".h4m", ".mt2", ".dat",
        ".bin", ".img", ".rom", ".sav", ".gci", ".lib", ".pdb"
    )
    $leaked = Get-ChildItem -Path $stageDir -Recurse -File | Where-Object {
        $forbiddenExts -contains $_.Extension.ToLowerInvariant()
    }
    if ($leaked) {
        $list = ($leaked | ForEach-Object { $_.FullName }) -join ", "
        throw "ZERO-COPYRIGHT GATE FAILED: Forbidden file(s) detected in itch.io payload: $list"
    }

    $cfgPath = Join-Path $stageDir "config\game_settings.template.json"
    if (Test-Path $cfgPath) {
        $cfg = Get-Content $cfgPath -Raw | ConvertFrom-Json
        if ($cfg.iso_path -ne "") {
            throw "CLEAN-CONFIG GATE FAILED: game_settings.template.json has non-empty iso_path."
        }
    }

    $exePath = Join-Path $stageDir "vj_port.exe"
    if (-not (Test-Path $exePath)) {
        throw "PACKAGE GATE FAILED: Missing vj_port.exe in extracted archive."
    }

    if ([string]::IsNullOrWhiteSpace($Version)) {
        if ($ZipPath -match "_(v[0-9]+\.[0-9]+\.[0-9]+[^_]*)_win64\.zip$") {
            $Version = $Matches[1].TrimStart('v')
        } elseif (-not [string]::IsNullOrWhiteSpace($Tag)) {
            $Version = $Tag.TrimStart('v')
        } else {
            $Version = (Get-Date -Format "yyyy.MM.dd")
        }
    }

    Write-Host "[itch-sync] Zero-copyright gate PASSED." -ForegroundColor Green
    Write-Host "[itch-sync] Target  : $ItchTarget" -ForegroundColor Green
    Write-Host "[itch-sync] Version : $Version" -ForegroundColor Green

    if ($DryRun) {
        Write-Host "[itch-sync] DryRun enabled; skipping butler push." -ForegroundColor Yellow
        return
    }

    if (-not (Get-Command butler -ErrorAction SilentlyContinue)) {
        throw "itch.io butler CLI not found in PATH. Download from https://itch.io/docs/butler/ and run 'butler login'."
    }

    & butler push $stageDir $ItchTarget --userversion $Version
    if ($LASTEXITCODE -ne 0) {
        throw "butler push failed with exit code $LASTEXITCODE"
    }
    Write-Host "[itch-sync] Successfully published $ItchTarget (v$Version)!" -ForegroundColor Green
}
finally {
    if (Test-Path $workDir) {
        Remove-Item -Path $workDir -Recurse -Force -ErrorAction SilentlyContinue
    }
}
