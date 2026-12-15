# translation-check.ps1
# Nightly translation status check, run by the "OSCAR Translation Check" scheduled task
# at 03:30.  Extracts origin/master into a temp folder (the working tree is never
# touched), runs lupdate against a throwaway copy of one .ts file to count strings that
# have not been through lupdate yet, counts unfinished translations per language, and
# emails a report when either number went up since the previous run.
#
# Machine-local files live in -ConfigDir (default C:\OSCAR\translation-check), outside
# the repo:  config.json (SMTP and paths), cred.xml (SMTP password, DPAPI-encrypted for
# the current Windows user), state.json (last run's counts), translation-check.log.
#
# Usage:
#   translation-check.ps1                 normal nightly run
#   translation-check.ps1 -DryRun         print the report; send nothing, save no state
#   translation-check.ps1 -SetCredential  prompt for the SMTP password and store it
#   translation-check.ps1 -TestEmail      send a test message
#
# Design: Notes/Design/2026-12-10-translation-status-check-design.md
#
# Copyright (c) 2026-2027 The OSCAR Team

param(
    [switch]$DryRun,
    [switch]$TestEmail,
    [switch]$SetCredential,
    [string]$ConfigDir = 'C:\OSCAR\translation-check'
)

$ErrorActionPreference = 'Stop'
Import-Module (Join-Path $PSScriptRoot 'TranslationCheck.psm1') -Force

$ConfigPath = Join-Path $ConfigDir 'config.json'
$CredPath   = Join-Path $ConfigDir 'cred.xml'
$StatePath  = Join-Path $ConfigDir 'state.json'
$LogPath    = Join-Path $ConfigDir 'translation-check.log'
$CurlExe    = Join-Path $env:SystemRoot 'System32\curl.exe'
$TarExe     = Join-Path $env:SystemRoot 'System32\tar.exe'
$Utf8NoBom  = New-Object System.Text.UTF8Encoding $false

<# Appends a timestamped line to the log and echoes it to the console. #>
function Write-Log([string]$Message) {
    $line = '[{0}] {1}' -f (Get-Date -Format 'yyyy-MM-dd HH:mm:ss'), $Message
    Write-Host $line
    if (Test-Path -LiteralPath $ConfigDir) {
        [System.IO.File]::AppendAllText($LogPath, $line + "`r`n", $Utf8NoBom)
    }
}

<#
  Runs a native program, optionally feeding text to its stdin, and returns
  @{ Code; Out; Err }.  Used instead of the call operator because Windows PowerShell 5.1
  turns native stderr into terminating errors under ErrorActionPreference Stop.
#>
function Invoke-Native([string]$Exe, [string[]]$Arguments, [string]$StdIn = $null) {
    $psi = New-Object System.Diagnostics.ProcessStartInfo
    $psi.FileName = $Exe
    $psi.Arguments = ($Arguments | ForEach-Object { '"' + ($_ -replace '"', '\"') + '"' }) -join ' '
    $psi.UseShellExecute = $false
    $psi.CreateNoWindow = $true
    $psi.RedirectStandardOutput = $true
    $psi.RedirectStandardError = $true
    $psi.RedirectStandardInput = ($null -ne $StdIn)
    if ($null -ne $StdIn) {
        # .NET Framework opens the child's stdin with Console.InputEncoding and writes its
        # preamble at once; a UTF-8 BOM there breaks curl's --config parsing.
        [Console]::InputEncoding = $Utf8NoBom
    }
    $p = [System.Diagnostics.Process]::Start($psi)
    $outTask = $p.StandardOutput.ReadToEndAsync()
    $errTask = $p.StandardError.ReadToEndAsync()
    if ($null -ne $StdIn) {
        # Write raw bytes: the StreamWriter would prepend a UTF-8 BOM, which curl rejects.
        $bytes = $Utf8NoBom.GetBytes($StdIn)
        $p.StandardInput.BaseStream.Write($bytes, 0, $bytes.Length)
        $p.StandardInput.Close()
    }
    $p.WaitForExit()
    return @{ Code = $p.ExitCode; Out = $outTask.Result; Err = $errTask.Result }
}

<# Runs a native program and throws with its output if it exits non-zero. #>
function Invoke-Checked([string]$What, [string]$Exe, [string[]]$Arguments) {
    $r = Invoke-Native $Exe $Arguments
    if ($r.Code -ne 0) {
        throw "$What failed (exit $($r.Code)):`n$($r.Out)$($r.Err)"
    }
    return $r
}

<# Loads config.json; throws naming any missing key. #>
function Read-Config {
    if (-not (Test-Path -LiteralPath $ConfigPath)) {
        throw "Configuration file not found: $ConfigPath"
    }
    $cfg = [System.IO.File]::ReadAllText($ConfigPath) | ConvertFrom-Json
    foreach ($key in 'SmtpHost', 'SmtpPort', 'User', 'From', 'To', 'Lupdate', 'RepoDir') {
        if (-not ($cfg.PSObject.Properties.Name -contains $key) -or -not $cfg.$key) {
            throw "Configuration key '$key' is missing in $ConfigPath"
        }
    }
    return $cfg
}

<# Escapes a value for a double-quoted string in a curl config file. #>
function ConvertTo-CurlQuoted([string]$Value) {
    return '"' + ($Value -replace '\\', '\\' -replace '"', '\"') + '"'
}

<#
  Sends a plain-text email over implicit TLS (smtps) with Windows' own curl.exe.
  The password reaches curl through stdin (--config -), never the command line.
#>
function Send-Report($Cfg, [string]$Subject, [string]$Body) {
    if (-not (Test-Path -LiteralPath $CredPath)) {
        throw "No stored SMTP password ($CredPath). Run translation-check.ps1 -SetCredential."
    }
    $cred = Import-Clixml -LiteralPath $CredPath
    $password = $cred.GetNetworkCredential().Password

    $now = Get-Date
    $offset = [System.TimeZoneInfo]::Local.GetUtcOffset($now)
    $sign = '+'
    if ($offset -lt [TimeSpan]::Zero) { $sign = '-' }
    $zone = '{0}{1:00}{2:00}' -f $sign, [Math]::Abs($offset.Hours), [Math]::Abs($offset.Minutes)
    $date = $now.ToString('ddd, dd MMM yyyy HH:mm:ss', [System.Globalization.CultureInfo]::InvariantCulture) + " $zone"

    $message = "From: $($Cfg.From)`r`nTo: $($Cfg.To)`r`nSubject: $Subject`r`nDate: $date`r`n" +
               "MIME-Version: 1.0`r`nContent-Type: text/plain; charset=utf-8`r`n" +
               "Content-Transfer-Encoding: 8bit`r`n`r`n" + ($Body -replace "(?<!`r)`n", "`r`n") + "`r`n"
    $msgFile = Join-Path $env:TEMP ('oscar-trcheck-' + [guid]::NewGuid().ToString('N') + '.eml')
    [System.IO.File]::WriteAllText($msgFile, $message, $Utf8NoBom)
    try {
        $curlCfg = @(
            'url = ' + (ConvertTo-CurlQuoted "smtps://$($Cfg.SmtpHost):$($Cfg.SmtpPort)")
            'user = ' + (ConvertTo-CurlQuoted "$($Cfg.User):$password")
            'mail-from = ' + (ConvertTo-CurlQuoted $Cfg.From)
            'mail-rcpt = ' + (ConvertTo-CurlQuoted $Cfg.To)
            'upload-file = ' + (ConvertTo-CurlQuoted ($msgFile -replace '\\', '/'))
            'ssl-reqd'
            'ssl-revoke-best-effort'
            'silent'
            'show-error'
            'max-time = 120'
        ) -join "`n"
        $r = Invoke-Native $CurlExe @('--config', '-') ($curlCfg + "`n")
        if ($r.Code -ne 0) {
            throw "Sending email via $($Cfg.SmtpHost):$($Cfg.SmtpPort) failed (curl exit $($r.Code)): $($r.Err.Trim())"
        }
    } finally {
        Remove-Item -LiteralPath $msgFile -Force -ErrorAction SilentlyContinue
    }
}

<#
  Extracts origin/master to a temp folder and measures it.
  Returns @{ Hash; Pending; Removed; Unfinished }.
#>
function Get-TranslationStatus($Cfg) {
    $repo = $Cfg.RepoDir
    Invoke-Checked 'git fetch' 'git' @('-C', $repo, 'fetch', '--quiet', 'origin', 'master') | Out-Null
    $hash = (Invoke-Checked 'git rev-parse' 'git' @('-C', $repo, 'rev-parse', 'origin/master')).Out.Trim()
    Write-Log "origin/master is $hash"

    $temp = Join-Path $env:TEMP ('oscar-trcheck-' + [guid]::NewGuid().ToString('N'))
    New-Item -ItemType Directory -Path $temp | Out-Null
    try {
        $tarFile = Join-Path $temp 'src.tar'
        Invoke-Checked 'git archive' 'git' @('-C', $repo, 'archive', '-o', $tarFile, $hash, 'oscar', 'Translations') | Out-Null
        Invoke-Checked 'tar' $TarExe @('-x', '-f', $tarFile, '-C', $temp) | Out-Null
        Remove-Item -LiteralPath $tarFile

        $trDir = Join-Path $temp 'Translations'
        # English (UK) is left out of the report and of the notify decision: most of its
        # entries are empty, so its count is noise.  It is still the lupdate probe below.
        $unfinished = Get-UnfinishedCounts $trDir @('English.en_UK')

        $probe = Join-Path $temp 'probe.ts'
        Copy-Item -LiteralPath (Join-Path $trDir 'English.en_UK.ts') -Destination $probe
        $before = Get-ActiveMessageCount $probe
        $lu = Invoke-Checked 'lupdate' $Cfg.Lupdate @('-no-obsolete', (Join-Path $temp 'oscar\oscar.pro'), '-ts', $probe)
        $counts = Get-LupdateCounts ($lu.Out + $lu.Err)
        $after = Get-ActiveMessageCount $probe
        $removed = $before - ($after - $counts.New)
        Write-Log "lupdate: $($counts.Found) source texts, $($counts.New) new, $removed removed"

        return @{ Hash = $hash; Pending = $counts.New; Removed = $removed; Unfinished = $unfinished }
    } finally {
        Remove-Item -LiteralPath $temp -Recurse -Force -ErrorAction SilentlyContinue
    }
}

# --------------------------------------------------------------------------------------
# Main
# --------------------------------------------------------------------------------------
if ($SetCredential) {
    $cfg = Read-Config
    $cred = Get-Credential -UserName $cfg.User -Message 'SMTP password for the OSCAR translation check'
    if ($null -eq $cred) { Write-Host 'Cancelled; nothing stored.'; exit 1 }
    $cred | Export-Clixml -LiteralPath $CredPath
    Write-Host "Stored (encrypted for $env:USERNAME on this machine): $CredPath"
    exit 0
}

$cfg = $null
try {
    $cfg = Read-Config
    if ($TestEmail) {
        Send-Report $cfg 'OSCAR translation check: test message' "This is a test message from translation-check.ps1 on $env:COMPUTERNAME."
        Write-Log 'Test email sent.'
        exit 0
    }

    Write-Log 'Translation check started.'
    $status = Get-TranslationStatus $cfg
    $previous = Read-CheckState $StatePath
    $notify = Test-ShouldNotify $previous $status.Pending $status.Unfinished
    $report = Format-Report $previous $status.Pending $status.Removed $status.Unfinished $status.Hash

    if ($DryRun) {
        Write-Host ''
        Write-Host "Would send email: $notify"
        Write-Host "Subject: $($report.Subject)"
        Write-Host ''
        Write-Host $report.Body
        exit 0
    }

    if ($notify) {
        Send-Report $cfg $report.Subject $report.Body
        Write-Log "Email sent: $($report.Subject)"
    } else {
        Write-Log 'No increase since the last check; no email.'
    }
    Save-CheckState $StatePath $status.Pending $status.Unfinished $status.Hash
    Write-Log 'Translation check finished.'
    exit 0
} catch {
    $err = $_.Exception.Message
    Write-Log "ERROR: $err"
    # Interactive runs report on the console only; the email/dialog fallback is for the
    # unattended nightly run.
    if ($DryRun -or $TestEmail) { exit 1 }
    $reported = $false
    if ($null -ne $cfg) {
        try {
            Send-Report $cfg 'OSCAR translation check FAILED' "The nightly translation check failed:`r`n`r`n$err`r`n`r`nLog: $LogPath"
            $reported = $true
        } catch {
            Write-Log "ERROR: could not email the failure: $($_.Exception.Message)"
        }
    }
    if (-not $reported) {
        $notifyScript = Join-Path $PSScriptRoot 'nightly-notify.ps1'
        & powershell -NoProfile -WindowStyle Hidden -File $notifyScript "OSCAR translation check FAILED -- $err (see $LogPath)"
    }
    exit 1
}
