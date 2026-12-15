# TranslationCheck.Tests.ps1
# Pester 3.4 tests for TranslationCheck.psm1, the pure functions behind the nightly
# translation status check (translation-check.ps1).
# Run: powershell -NoProfile -Command "Invoke-Pester .\Building\Windows\TranslationCheck.Tests.ps1"
#
# Copyright (c) 2026-2027 The OSCAR Team

Import-Module (Join-Path $PSScriptRoot 'TranslationCheck.psm1') -Force

# Builds a minimal Qt Linguist .ts file whose messages carry the given translation types
# ('' = finished, 'unfinished', 'vanished', 'obsolete').
function New-TsContent([string[]]$Types) {
    $msgs = foreach ($t in $Types) {
        $attr = ''
        if ($t) { $attr = " type=`"$t`"" }
        "<message><source>s</source><translation$attr>x</translation></message>"
    }
    return "<?xml version=`"1.0`" encoding=`"utf-8`"?>`n<!DOCTYPE TS>`n<TS version=`"2.1`"><context><name>C</name>" +
           ($msgs -join '') + "</context></TS>"
}

Describe 'Get-LupdateCounts' {
    It 'parses the found and new counts when nothing is new' {
        $r = Get-LupdateCounts "Updating 'x.ts'...`n    Found 4092 source text(s) (0 new and 4092 already existing)`n"
        $r.Found | Should Be 4092
        $r.New | Should Be 0
    }
    It 'parses a non-zero new count' {
        $r = Get-LupdateCounts "    Found 4092 source text(s) (7 new and 4085 already existing)"
        $r.New | Should Be 7
    }
    It 'throws when the summary line is missing' {
        { Get-LupdateCounts "garbage" } | Should Throw
    }
}

Describe 'Get-UnfinishedCounts' {
    It 'counts unfinished messages in top-level .ts files only' {
        $dir = Join-Path $TestDrive 'tr'
        New-Item -ItemType Directory -Path (Join-Path $dir 'qt') -Force | Out-Null
        Set-Content -Path (Join-Path $dir 'a.ts') -Value (New-TsContent @('unfinished', 'unfinished', 'vanished', '')) -Encoding UTF8
        Set-Content -Path (Join-Path $dir 'qt\b.ts') -Value (New-TsContent @('unfinished')) -Encoding UTF8
        $r = Get-UnfinishedCounts $dir
        $r.Count | Should Be 1
        $r['a'] | Should Be 2
    }
    It 'skips excluded languages' {
        $dir = Join-Path $TestDrive 'tr2'
        New-Item -ItemType Directory -Path $dir -Force | Out-Null
        Set-Content -Path (Join-Path $dir 'a.ts') -Value (New-TsContent @('unfinished')) -Encoding UTF8
        Set-Content -Path (Join-Path $dir 'English.en_UK.ts') -Value (New-TsContent @('unfinished')) -Encoding UTF8
        $r = Get-UnfinishedCounts $dir @('English.en_UK')
        $r.Count | Should Be 1
        $r.Contains('English.en_UK') | Should Be $false
    }
}

Describe 'Get-ActiveMessageCount' {
    It 'excludes obsolete and vanished messages' {
        $f = Join-Path $TestDrive 'active.ts'
        Set-Content -Path $f -Value (New-TsContent @('', 'unfinished', 'obsolete', 'vanished')) -Encoding UTF8
        Get-ActiveMessageCount $f | Should Be 2
    }
}

Describe 'Read-CheckState' {
    It 'returns null for a missing file' {
        Read-CheckState (Join-Path $TestDrive 'nope.json') | Should BeNullOrEmpty
    }
    It 'returns null for an unparseable file' {
        $f = Join-Path $TestDrive 'bad.json'
        Set-Content -Path $f -Value '{not json'
        Read-CheckState $f | Should BeNullOrEmpty
    }
    It 'round-trips a saved state' {
        $f = Join-Path $TestDrive 'state.json'
        Save-CheckState $f 3 ([ordered]@{ 'Francais.fr' = 10; 'Deutsch.de' = 0 }) 'abc123'
        $s = Read-CheckState $f
        $s.Pending | Should Be 3
        $s.Hash | Should Be 'abc123'
        $s.Unfinished['Francais.fr'] | Should Be 10
        $s.Unfinished['Deutsch.de'] | Should Be 0
    }
}

Describe 'Test-ShouldNotify' {
    $prev = @{ Pending = 3; Unfinished = @{ a = 10; b = 5 }; Hash = 'h' }
    It 'notifies on the first run' {
        Test-ShouldNotify $null 0 @{ a = 1 } | Should Be $true
    }
    It 'stays quiet when nothing changed' {
        Test-ShouldNotify $prev 3 @{ a = 10; b = 5 } | Should Be $false
    }
    It 'notifies when the pending count rises' {
        Test-ShouldNotify $prev 5 @{ a = 10; b = 5 } | Should Be $true
    }
    It 'stays quiet when the pending count falls' {
        $p = @{ Pending = 5; Unfinished = @{ a = 10; b = 5 }; Hash = 'h' }
        Test-ShouldNotify $p 3 @{ a = 10; b = 5 } | Should Be $false
    }
    It 'notifies when a language unfinished count rises' {
        Test-ShouldNotify $prev 3 @{ a = 11; b = 5 } | Should Be $true
    }
    It 'notifies when a new language appears with unfinished strings' {
        Test-ShouldNotify $prev 3 @{ a = 10; b = 5; x = 4 } | Should Be $true
    }
    It 'stays quiet when a language is removed' {
        Test-ShouldNotify $prev 3 @{ a = 10 } | Should Be $false
    }
}

Describe 'Format-Report' {
    $prev = @{ Pending = 0; Unfinished = @{ a = 100; b = 5 }; Hash = 'h' }
    It 'names the pending count in the subject' {
        $r = Format-Report $prev 7 0 ([ordered]@{ a = 100; b = 5 }) '51084ac7da9a'
        $r.Subject | Should Match '7 strings await lupdate'
    }
    It 'uses the singular for one pending string' {
        $r = Format-Report $prev 1 0 ([ordered]@{ a = 100; b = 5 }) '51084ac7da9a'
        $r.Subject | Should Match '1 string awaits lupdate'
    }
    It 'reports backlog growth in the subject when nothing awaits lupdate' {
        $r = Format-Report $prev 0 0 ([ordered]@{ a = 112; b = 5 }) '51084ac7da9a'
        $r.Subject | Should Match 'translation backlog grew'
    }
    It 'shows the signed change per language' {
        $r = Format-Report $prev 0 0 ([ordered]@{ a = 112; b = 2; x = 4 }) '51084ac7da9a'
        $r.Body | Should Match 'a\s+112\s+\+12'
        $r.Body | Should Match 'b\s+2\s+-3'
        $r.Body | Should Match 'x\s+4\s+new'
    }
}
