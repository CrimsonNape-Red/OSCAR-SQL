# TranslationCheck.psm1
# Pure functions for the nightly translation status check (translation-check.ps1):
# parsing lupdate's summary, counting messages in Qt Linguist .ts files, keeping the
# previous night's counts, deciding whether to notify, and formatting the email.
# No network, git or lupdate calls here, so everything is testable with Pester
# (see TranslationCheck.Tests.ps1).
#
# Copyright (c) 2026-2027 The OSCAR Team

Set-StrictMode -Version 2.0

<#
.SYNOPSIS
  Parses lupdate's "Found N source text(s) (M new and K already existing)" line.
.OUTPUTS
  Hashtable @{ Found = [int]; New = [int] }. Throws when the line is absent, so a change
  in lupdate's wording surfaces as an error instead of a silent zero.
#>
function Get-LupdateCounts([string]$Output) {
    $m = [regex]::Match($Output, 'Found (\d+) source texts?(?:\(s\))? \((\d+) new and \d+ already existing\)')
    if (-not $m.Success) {
        throw "lupdate output has no 'Found N source text(s) (M new ...)' line:`n$Output"
    }
    return @{ Found = [int]$m.Groups[1].Value; New = [int]$m.Groups[2].Value }
}

<#
.SYNOPSIS
  Loads a .ts file and returns its <translation> elements.
#>
function Get-TsTranslations([string]$TsPath) {
    $doc = New-Object System.Xml.XmlDocument
    $doc.XmlResolver = $null
    $doc.Load($TsPath)
    return $doc.SelectNodes('//message/translation')
}

<#
.SYNOPSIS
  Counts the messages in a .ts file that are still in use (not obsolete or vanished).
#>
function Get-ActiveMessageCount([string]$TsPath) {
    $n = 0
    foreach ($t in (Get-TsTranslations $TsPath)) {
        $type = $t.GetAttribute('type')
        if ($type -ne 'obsolete' -and $type -ne 'vanished') { $n++ }
    }
    return $n
}

<#
.SYNOPSIS
  Counts unfinished translations in each top-level .ts file of a Translations folder.
.DESCRIPTION
  Subfolders (Translations\qt, the pre-translated Qt strings) are not scanned, nor are
  the files whose base names are listed in $Exclude.
.OUTPUTS
  Ordered hashtable: file base name (e.g. "Francais.fr") -> unfinished count.
#>
function Get-UnfinishedCounts([string]$TranslationsDir, [string[]]$Exclude = @()) {
    $result = [ordered]@{}
    foreach ($f in (Get-ChildItem -Path $TranslationsDir -Filter '*.ts' -File | Sort-Object Name)) {
        if ($Exclude -contains $f.BaseName) { continue }
        $n = 0
        foreach ($t in (Get-TsTranslations $f.FullName)) {
            if ($t.GetAttribute('type') -eq 'unfinished') { $n++ }
        }
        $result[$f.BaseName] = $n
    }
    return $result
}

<#
.SYNOPSIS
  Writes the counts of a successful run to the state file (UTF-8, no BOM).
#>
function Save-CheckState([string]$Path, [int]$Pending, $Unfinished, [string]$Hash) {
    $obj = [ordered]@{ Pending = $Pending; Hash = $Hash; Unfinished = $Unfinished }
    $json = $obj | ConvertTo-Json -Depth 4
    [System.IO.File]::WriteAllText($Path, $json, (New-Object System.Text.UTF8Encoding $false))
}

<#
.SYNOPSIS
  Reads the previous run's counts.
.OUTPUTS
  $null when the file is missing or unreadable (treated as a first run), otherwise
  @{ Pending = [int]; Unfinished = hashtable; Hash = [string] }.
#>
function Read-CheckState([string]$Path) {
    if (-not (Test-Path -LiteralPath $Path)) { return $null }
    try {
        $raw = [System.IO.File]::ReadAllText($Path)
        $obj = $raw | ConvertFrom-Json -ErrorAction Stop
        $unf = @{}
        foreach ($p in $obj.Unfinished.PSObject.Properties) { $unf[$p.Name] = [int]$p.Value }
        return @{ Pending = [int]$obj.Pending; Unfinished = $unf; Hash = [string]$obj.Hash }
    } catch {
        return $null
    }
}

<#
.SYNOPSIS
  Decides whether tonight's counts warrant an email.
.DESCRIPTION
  True on the first run, when more strings await lupdate than last time, or when any
  language has more unfinished translations than last time (a new language counts from 0).
  Falling counts and removed languages never notify.
#>
function Test-ShouldNotify($Previous, [int]$Pending, $Unfinished) {
    if ($null -eq $Previous) { return $true }
    if ($Pending -gt $Previous.Pending) { return $true }
    foreach ($lang in $Unfinished.Keys) {
        $old = 0
        if ($Previous.Unfinished.ContainsKey($lang)) { $old = $Previous.Unfinished[$lang] }
        if ($Unfinished[$lang] -gt $old) { return $true }
    }
    return $false
}

<#
.SYNOPSIS
  Builds the email subject and plain-text body.
.OUTPUTS
  @{ Subject = [string]; Body = [string] }
#>
function Format-Report($Previous, [int]$Pending, [int]$Removed, $Unfinished, [string]$Hash) {
    $short = $Hash
    if ($short.Length -gt 8) { $short = $short.Substring(0, 8) }

    if ($Pending -eq 1) {
        $subject = 'OSCAR translations: 1 string awaits lupdate'
    } elseif ($Pending -gt 1) {
        $subject = "OSCAR translations: $Pending strings await lupdate"
    } elseif ($null -eq $Previous) {
        $subject = 'OSCAR translations: baseline status'
    } else {
        $subject = 'OSCAR translations: translation backlog grew'
    }

    $lines = New-Object System.Collections.Generic.List[string]
    $lines.Add("Translation status for origin/master $short")
    $lines.Add('')
    $lines.Add("Strings in the code not yet in the .ts files (lupdate needed): $Pending")
    $lines.Add("Strings removed from the code since the last lupdate: $Removed")
    $lines.Add('')
    $lines.Add('Unfinished translations per language (change since last check):')
    $lines.Add('')
    $total = 0
    foreach ($lang in $Unfinished.Keys) {
        $now = [int]$Unfinished[$lang]
        $total += $now
        if ($null -eq $Previous) {
            $delta = ''
        } elseif (-not $Previous.Unfinished.ContainsKey($lang)) {
            $delta = 'new'
        } else {
            $d = $now - [int]$Previous.Unfinished[$lang]
            if ($d -gt 0) { $delta = "+$d" } else { $delta = "$d" }
        }
        $lines.Add(('  {0,-22} {1,6}  {2,6}' -f $lang, $now, $delta))
    }
    $lines.Add('')
    $lines.Add(('  {0,-22} {1,6}' -f 'Total', $total))
    return @{ Subject = $subject; Body = ($lines -join "`r`n") }
}

Export-ModuleMember -Function Get-LupdateCounts, Get-ActiveMessageCount, Get-UnfinishedCounts,
    Save-CheckState, Read-CheckState, Test-ShouldNotify, Format-Report
