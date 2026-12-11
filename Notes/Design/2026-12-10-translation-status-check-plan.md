# Nightly Translation Status Check Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** A 03:30 scheduled PowerShell script that emails when strings await `lupdate` or the
unfinished-translation count grows.

**Architecture:** Pure functions (parsing, counting, comparing, formatting) live in a module
that Pester tests directly; a thin runner script does git, lupdate, curl and file I/O.

**Tech Stack:** Windows PowerShell 5.1, Pester 3.4.0 (built in), Qt 6.12.0 `lupdate`,
`C:\Windows\System32\curl.exe` (8.23.0, `smtps`).

**Spec:** `Notes/Design/2026-12-10-translation-status-check-design.md`

## Global Constraints

- PowerShell 5.1 only: no `??`, `?.`, ternary, `&&`; `ConvertFrom-Json` returns PSCustomObject.
- No personal data in tracked files: SMTP host, user name and addresses live only in
  `C:\OSCAR\translation-check\config.json`.
- Never write to `C:\OSCAR\OSCAR-code` working tree; only `git fetch` and `git archive`.
- Password never on a command line or in a plain file: `Export-Clixml` + curl `--config -` on stdin.
- File headers: brief description + "Copyright (c) 2026 The OSCAR Team".
- Write files UTF-8 without BOM (state, config, curl message).

## Review Focus

1. lupdate output wording differs (e.g. "1 source text" singular, or a Qt version prints it
   differently) → parse fails loudly with an error email, never reports 0. Test in Task 1.
2. A `.ts` file added or removed since last night → new language compares against 0, removed
   language is ignored; no crash. Test in Task 1.
3. `state.json` missing or corrupt → treated as first run (baseline email), not a failure. Test in Task 1.
4. SMTP refused (wrong password, server down) → curl exit code non-zero is caught, logged, and
   falls back to the `nightly-notify.ps1` dialog. Covered by Task 3 manual check with a bad password.
5. Machine asleep / user logged off at 03:30 → task set to "run as soon as possible after a
   missed start". Task 4.

---

### Task 1: Pure-function module with tests

**Files:**
- Create: `Building/Windows/TranslationCheck.psm1`
- Test: `Building/Windows/TranslationCheck.Tests.ps1`

**Interfaces:**
- Produces:
  - `Get-LupdateCounts([string]$Output) -> @{ Found=[int]; New=[int] }` — throws if the
    `Found N source text(s) (M new and K already existing)` line is absent.
  - `Get-ActiveMessageCount([string]$TsPath) -> [int]` — messages whose `<translation>` is not
    `obsolete`/`vanished`.
  - `Get-UnfinishedCounts([string]$TranslationsDir) -> [ordered] hashtable` language file
    base name (e.g. `Francais.fr`) → count of `type="unfinished"`; top-level `*.ts` only, not `qt/`.
  - `Read-CheckState([string]$Path) -> $null | @{ Pending=[int]; Unfinished=hashtable; Hash=[string] }`
    — `$null` for missing or unparseable file.
  - `Test-ShouldNotify($Previous, [int]$Pending, [hashtable]$Unfinished) -> [bool]` — true if
    `$Previous` is `$null`, `Pending` rose, or any language's count rose (missing old = 0).
  - `Format-Report($Previous, [int]$Pending, [int]$Removed, [hashtable]$Unfinished, [string]$Hash) -> @{ Subject=[string]; Body=[string] }`
    — body has pending/removed lines, short hash, and one row per language: name, count, signed
    delta (`+12`, `0`, `-3`, or `new`).

- [ ] **Step 1: Write the failing tests** — Pester 3 syntax (`Describe`/`It`/`Should Be`):
  - `Get-LupdateCounts` on `"    Found 4092 source text(s) (0 new and 4092 already existing)"` → Found 4092, New 0;
    on `"(7 new and 4085 already existing)"` variant → New 7; on `"garbage"` → `Should Throw`.
  - `Get-UnfinishedCounts` on a TestDrive folder with `a.ts` (2 `unfinished`, 1 `vanished`,
    1 finished) and `qt/b.ts` (1 `unfinished`) → returns only `a` = 2.
  - `Get-ActiveMessageCount` on a 4-message file with 1 obsolete, 1 vanished → 2.
  - `Read-CheckState` on missing path → `$null`; on `"{not json"` → `$null`; round-trips a saved state.
  - `Test-ShouldNotify`: `$null` previous → true; same numbers → false; Pending 3→5 → true;
    Pending 5→3 with unfinished unchanged → false; new language `x`=4 → true; language removed → false.
  - `Format-Report`: subject contains `"7 strings await lupdate"` when Pending 7, else
    `"translation backlog grew"`; body contains `"+12"` for a language that went 100→112.
- [ ] **Step 2: Run** `powershell -NoProfile -Command "Invoke-Pester .\Building\Windows\TranslationCheck.Tests.ps1"` — expect failures (module missing).
- [ ] **Step 3: Implement the module.** Use `[xml]` parsing for `.ts` files (they are valid XML);
  `Export-ModuleMember` the six functions.
- [ ] **Step 4: Run Pester again** — expect `Failed: 0`.
- [ ] **Step 5: Commit** (ask the user first).

### Task 2: Runner script — gather counts, dry run

**Files:**
- Create: `Building/Windows/translation-check.ps1`

**Interfaces:**
- Consumes: all Task 1 functions.
- Produces: `translation-check.ps1 [-DryRun] [-TestEmail] [-SetCredential]`; exit 0 on success, 1 on failure.
  Config keys in `config.json`: `SmtpHost`, `SmtpPort`, `User`, `From`, `To`, `Lupdate`, `RepoDir`.

- [ ] **Step 1: Implement the gather path:** read config; `git -C $RepoDir fetch origin master`;
  `git archive origin/master oscar Translations` piped to `tar -x -C $temp` (System32 `tar.exe`;
  fall back to the whole tree if lupdate reports missing files); copy `Translations\English.en_UK.ts`
  to `$temp\probe.ts`; record `Get-ActiveMessageCount`; run `lupdate -no-obsolete $temp\oscar\oscar.pro -ts $temp\probe.ts`;
  `Removed = before - (after - New)`; `Get-UnfinishedCounts $temp\Translations`; `Remove-Item $temp` in `finally`.
  Log each step with timestamps to `C:\OSCAR\translation-check\translation-check.log`.
- [ ] **Step 2: `-DryRun`** prints the `Format-Report` output and whether it would send; saves no state.
- [ ] **Step 3: Verify:** create `config.json` (values from the user), run `.\translation-check.ps1 -DryRun`.
  Expected: pending 0, removed 0 (lupdate ran 2026-12-09), 31 languages listed, working tree
  `git status --short` unchanged, temp folder gone.
- [ ] **Step 4: Commit** (ask first).

### Task 3: Email sending and failure path

**Files:**
- Modify: `Building/Windows/translation-check.ps1`

- [ ] **Step 1: `-SetCredential`:** `Get-Credential -UserName $config.User` → `Export-Clixml cred.xml`.
- [ ] **Step 2: `Send-Report($Subject, $Body)`:** write an RFC 5322 message (From, To, Subject, Date,
  `Content-Type: text/plain; charset=utf-8`, CRLF line endings) to a temp file; run curl with
  `--config -`, piping `url = "smtps://host:465"`, `user = "user:password"`, `mail-from`, `mail-rcpt`,
  `upload-file`, `ssl-reqd`; delete the temp file; throw on non-zero exit including curl's stderr.
- [ ] **Step 3: Main flow:** gather → `Read-CheckState` → `Test-ShouldNotify` → send if true →
  save state (`Pending`, `Unfinished`, `Hash`) only after a successful run. Any exception: log it,
  try `Send-Report` with subject "OSCAR translation check FAILED", and if that throws too, call
  `nightly-notify.ps1` with the message; exit 1.
- [ ] **Step 4: `-TestEmail`** sends "OSCAR translation check: test message".
- [ ] **Step 5: Verify:** user runs `! powershell -File Building\Windows\translation-check.ps1 -SetCredential`,
  then `-TestEmail` → mail arrives. Temporarily point `cred.xml` at a wrong password copy → dialog appears, exit 1.
  Run once normally → baseline email arrives, `state.json` written. Run again → no email.
- [ ] **Step 6: Commit** (ask first).

### Task 4: Scheduled task and notes

**Files:**
- Modify: `Notes/Design/2026-12-10-translation-status-check-design.md` (status line only)

- [ ] **Step 1: Register** "OSCAR Translation Check": daily 03:30, user Guy, interactive/limited (same as
  the nightly task), action `powershell -NoProfile -WindowStyle Hidden -ExecutionPolicy Bypass -File C:\OSCAR\OSCAR-code\Building\Windows\translation-check.ps1`,
  `-StartWhenAvailable`, execution limit 30 min. Ask the user before registering.
- [ ] **Step 2: Verify:** `Start-ScheduledTask` it once; log shows a completed run, `LastTaskResult` 0, no email (unchanged).
- [ ] **Step 3: Mark the design "implemented"** and commit (ask first).
