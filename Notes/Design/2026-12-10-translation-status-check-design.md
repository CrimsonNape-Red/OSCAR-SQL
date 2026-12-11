# Nightly translation status check — design

Date: 2026-12-10. Status: implemented 2026-12-10. Plan: `2026-12-10-translation-status-check-plan.md`.

## Intent

Tell the lead developer by email, the morning after, when (a) strings in the code have not yet
been through `lupdate`, or (b) the translation backlog has grown since the previous check.
`lupdate` is run by hand in batches, so this is a reminder, not an automation of it.

## Goals / non-goals

- Goal: an email only when something changed; a quiet night sends nothing.
- Non-goal: running `lupdate`, committing, or touching the working tree.
- Anti-goal: daily nagging about the same unchanged backlog.

## Approaches considered

1. **Separate scheduled task at 03:30** — chosen. Independent of `nightly-build.bat`, runs even
   when the build fails or exits early; no edit to a script that guards against its own
   modification.
2. Final step of `nightly-build.bat` — rejected: skipped whenever the bat exits early, and
   editing the bat is touchy.

## Design

- **Script:** `Building/Windows/translation-check.ps1` (tracked, Windows PowerShell 5.1).
- **Machine-local files** in `C:\OSCAR\translation-check\` (outside the repo):
  `config.json` (SMTP host, port 465, from, to, user name, lupdate path),
  `cred.xml` (password via `Export-Clixml`, DPAPI-encrypted for the user's Windows account),
  `state.json` (last night's counts), and the log `translation-check.log`.
- **Source of truth:** `git fetch origin master`, then `git archive origin/master` extracted to
  a temp folder. Read-only on the repo; uncommitted work never affects the counts.
- **(a) Pending lupdate:** copy one committed `.ts` to the temp folder and run
  `lupdate -no-obsolete oscar.pro -ts <copy>` (Qt 6.12.0 msvc2022_64, ~18 s). Parse
  `Found N source text(s) (M new …)`; M = strings waiting for lupdate. Also report strings
  removed from the code (active messages before vs. after, minus the new ones).
- **(b) Backlog:** for every `Translations/*.ts` (not `qt/`), count messages whose translation
  is `type="unfinished"`, excluding obsolete/vanished.
- **When to email:** pending count went up, or any language's unfinished count went up,
  compared with `state.json`. First run (no state) sends a baseline email. State is saved
  after every successful run.
- **Email body:** plain text — pending new/removed strings, the origin/master hash, and a
  per-language table of unfinished counts with the change since last check.
- **Sending:** Windows' own `curl.exe` (System32, has `smtps`) to `smtps://host:465`. The
  password goes to curl on stdin (`--config -`), never on the command line or in a file.
- **Failures** (git, lupdate, parse, SMTP): logged; the script tries to email the error, and if
  that fails too, shows the existing `nightly-notify.ps1` dialog.
- **Setup switches:** `-SetCredential` (prompts once, writes `cred.xml`), `-TestEmail` (sends a
  test message), `-DryRun` (prints what it would send, saves no state).
- **Scheduled task:** "OSCAR Translation Check", daily 03:30, same account as the nightly task.
- Temp folder removed at the end, whatever the outcome.

## Left to the builder

- Whether `git archive` takes the whole tree or just `oscar/` + `Translations/` (whatever
  `lupdate oscar.pro` needs).
- Exact email wording and subject line.
