# AI Analysis Prompt

2026-12-12. Draft idea, not scheduled. OSCAR builds a text prompt from a profile's recent data;
the user copies it into the AI chat of their choice (ChatGPT, Claude, Gemini, Copilot, a local
model) and gets a plain-language reading of how therapy is going.

OSCAR itself never talks to an AI service: no accounts, no API keys, no cost, no network code,
and the user decides what leaves their computer.

**Decided 2026-12-15:** OSCAR only drafts the prompt. The user can change any of it, and must
paste it into an AI themselves; OSCAR has no "send to" button and no link to any particular AI.
The question and the choice of AI are then the user's, which lessens the "OSCAR told me to ..."
problem.

## Background

A hand-run analysis of one profile's last four months (AirSense 10 AutoSet) used roughly the
data set below and reached useful conclusions: obstructive events well controlled, a slow
multi-year rise in central apneas that was not pressure-related, and fragmented usage as the
largest opportunity. Everything it needed is in the database; most of it is plain SQL.

## The prompt

Fixed text with `{placeholders}` that OSCAR fills in. Example values in parentheses are
illustrations, not output.

```text
You are helping me understand data from my PAP (CPAP/APAP/BiPAP) machine. The data below
was exported by OSCAR (Open Source CPAP Analysis Reporter) from my machine's SD card.

IMPORTANT GROUND RULES
- You are not my doctor. Frame any suggested setting change as something for me to discuss
  with my clinician or equipment provider, and say how strong the evidence for it is.
- Treat the machine's event flags as reported. Do not re-score or second-guess individual
  events; reason about patterns.
- If the data is too thin to support a conclusion, say so instead of guessing.
- If anything in the data could indicate a safety concern (e.g. a high or rising central
  apnea index, low oxygen saturation, very low usage), point it out clearly.
- Ask me follow-up questions if my answers would change your advice.

ABOUT THE DATA
- Machine: {brand} {model} ({series}). Therapy mode: {mode}.
- Data covers {first_date} to {last_date}; {nights_with_data} nights have data.
- An "OSCAR day" runs noon to noon, so a night is labelled with the date it started.
- AHI = apneas + hypopneas per hour of mask-on time. OA = obstructive apnea,
  CA = central (clear airway) apnea, H = hypopnea, UA = unclassified apnea, RERA = respiratory
  effort-related arousal. Counts are as reported by the machine.
- Pressure is in cmH2O; leak is in L/min. {leak_note}
  (e.g. "This machine reports unintentional leak; its large-leak threshold is 24 L/min.")
- Fields marked "n/a" are not reported by this machine.

CURRENT SETTINGS
{settings_list}
  (e.g. "Mode APAP; Min 9.0; Max 12.0; EPR Full time, level 2; Ramp off; Humidity 7, auto")

SETTINGS HISTORY (date a setting changed: old -> new)
{settings_changes}

NIGHTLY DATA, MOST RECENT {N} NIGHTS (CSV)
date,hours,sessions,AHI,OA,CA,H,UA,RERA,p_median,p_95,p_max,pct_time_at_max,leak_median,leak_95,leak_max,flow_lim_95,snore_95,spo2_avg,spo2_min
{nightly_rows}

MONTHLY TRENDS, LAST {M} MONTHS (CSV; indices are events per hour)
month,nights,avg_hours,AHI,OAI,CAI,HI,UAI,p_95,leak_95
{monthly_rows}

EVENT CONTEXT, LAST {N} NIGHTS
- Median pressure overall: {p_med_all}; at central apneas: {p_med_ca}; at obstructive
  apneas: {p_med_oa}; at hypopneas: {p_med_h}.
- Central apnea rate by time into session: first 20 min {ca_0_20}/h, 20-60 min {ca_20_60}/h,
  after 60 min {ca_60}/h.
- Median gap between consecutive central apneas: {ca_gap} s; share under 90 s: {ca_cluster_pct}.
- Session length: median {sess_median} min; {sess_short_pct} of sessions under 60 min.

ABOUT ME (filled in by me; leave blank if I prefer)
- How I feel (sleepiness, morning headaches, dry mouth, waking up): {user_symptoms}
- Mask type and any comfort problems: {user_mask}
- Relevant conditions or medications (e.g. heart problems, opioids, sleep aids): {user_medical}
- What I most want to know: {user_question}

PLEASE RESPOND WITH
1. A short overall verdict: is therapy working?
2. What is going well.
3. Problems or trends, each with the evidence from the data.
4. Questions worth raising with my clinician, most important first, each with the evidence
   behind it and how strong that evidence is (strong / moderate / weak).
5. Questions for me, if any.
Use plain language. Keep it under about 500 words unless I ask for more.
```

Item 4 asks for questions, not setting changes, on purpose: the default text is OSCAR's, so it
should not ask an AI for treatment advice. A user who wants suggestions can add that.

## Where the data comes from

| Block | Source |
|---|---|
| Machine, mode | `machines` (brand, model, series); mode from `session_settings` |
| Settings, history | `session_settings` per session; a change is a value differing from the previous session's |
| Nightly rows | `daily_summaries`; flow limitation, snore and pressure median from `session_channels` |
| % time at max pressure | `session_channel_values` (time at each value) for the Pressure channel, against the PressureMax setting |
| Monthly rows | `daily_summaries` grouped by month; indices = event sums / hour sums, not averages of nightly AHI |
| Event context | Decoded Pressure event list (`event_data`) plus `respiratory_events` times. The only block that needs BLOB decoding; can be left out of a first version |

Gotchas:
- `daily_summaries.pressure_95th` and `leak_total_95th` hold a true 95th percentile since
  85d350c6 (#212; they held the 90th before). Existing rows are repaired once per profile at
  load, so a profile not opened since that fix still has the old values.
- The `leak_total_*` columns hold the *unintentional* leak, despite the name. Total leak is in
  `session_channels` (channel `LeakTotal`).
- Use `Machine::hasChannel()` to decide "n/a" versus 0; zero-count channels are not stored.
- ResMed summary-only nights have fractional event counts; print them rounded.
- `{leak_note}` needs a small per-loader table: which leak the machine reports (total or
  unintentional) and its large-leak threshold.

## Privacy

- No name, serial number, date of birth, user or doctor details anywhere in the prompt.
  Dates stay; trends need them.
- Show the finished prompt in editable boxes before it is copied, so the user sees exactly
  what will leave the computer and can change or delete any of it.
- The "About me" answers are typed into fields in the dialog, not left as placeholders in the
  text; nothing typed there is saved unless the user asks.

## UI sketch

A menu item (e.g. under File or Help) opens a dialog: period (last 30 / 90 nights), months of
trend (12 / 24), the four "About me" fields, the prompt, and **Copy to clipboard** / **Save as
text file**. A short note in the dialog says OSCAR sends nothing anywhere and that AI advice is
not a substitute for the clinician.

The prompt is shown in two boxes, both editable; copying or saving joins them:

- **Instructions:** the ground rules and what to respond with. Edits are remembered for next
  time; **Reset to default** restores OSCAR's text.
- **Data:** everything OSCAR fills in, plus the "About me" answers. Rebuilt when the period or
  an answer changes, after asking if the user has edited it. Never remembered.

## Size

A sample filled in by hand (30 nights, 24 months, all blocks) came to 7.4 KB, which fits any
chat box. Most of it is the nightly table. Keep N and M adjustable rather than adding more
columns.

## Phase 2 (parked): read-only access for AIs with tools

**Parked 2026-12-15.** An official MCP server would plug OSCAR directly into an AI, with no
paste step, which works against the decision at the top of this note. MCP access is left to
third-party projects (see Prior art). The design is kept below for reference.

The prompt works with any AI but carries a fixed summary. An AI that can run tools (Claude
Code, Claude Desktop and others through MCP, the Model Context Protocol) could instead query
the data itself and follow a hunch, e.g. "what was the pressure when the central apneas
happened?". Phase 2 offers that, for users who want it.

**Shape:** a small local MCP server, started by the user's AI client over stdio, that opens
`oscar.db` read-only and offers named tools rather than raw SQL. Named tools keep the model
away from the parts that are easy to get wrong: BLOB decoding, gains, change-point series,
the noon-to-noon day, and the misnamed leak columns (#212).

**Tools (first cut):**

| Tool | Returns |
|---|---|
| `list_profiles` | Profile names and their CPAP machines (brand, model, data range); no serials |
| `nightly_summary(profile, from, to)` | The prompt's nightly rows |
| `monthly_trend(profile, months)` | The prompt's monthly rows |
| `settings(profile, date)` / `settings_history(profile)` | Settings in force on a date; changes over time, with option names, not raw values |
| `events(profile, night, types)` | Flagged events with times |
| `channel_series(profile, night, channel, resolution)` | A decoded, time-weighted series (pressure, leak, flow limitation, ...) at a chosen resolution, e.g. 10 s |
| `pressure_at_events(profile, from, to)` | The prompt's event context block |
| `channel_stats(profile, from, to, channel)` | Time-weighted median / 95th / max and time above a value |

**Rules:**
- Opens the database with `mode=ro`; never writes, so it can run while OSCAR is open.
- Takes the profile as a parameter. Every profile is `active`, so "first active profile" is
  not a usable default.
- Returns no serial numbers, `user_info` or `doctor_info`.
- Reports what the machine reports; no built-in verdicts ("AHI under 5 is excellent").
  Interpretation is the AI's and the user's.
- Results stay small: a night's series is decimated to the requested resolution, never the
  raw 25 Hz flow waveform.

**Where it lives:** probably a Python script shipped beside OSCAR or in `UserResources/`
(needs Python plus the `mcp` package; bring-your-own Python, as for the script library). A
version built into OSCAR itself would avoid the Python dependency but needs MCP plumbing in
C++; decide later.

**Prior art:** a user-written MCP server seen in 2026 read only `daily_summaries`, always
picked the first profile, opened the database read-write, passed serial numbers to the model
and hard-coded verdicts. It shows how little code the transport needs; the rules above
address what it got wrong.

Two public servers read `oscar.db` (source read in part 2026-12-15, neither one run). Both are
Python, use stdio and open the database with `mode=ro`:

- [Barbaroso/oscar-mcp](https://github.com/Barbaroso/oscar-mcp) (GPL-3.0): 11 tools, including
  settings history, events and a guarded `run_sql`. Withholds serial numbers and personal
  fields by default. Adds AHI severity bands. The better starting point of the two.
- [mikemcg87/oscar-mcp](https://github.com/mikemcg87/oscar-mcp) (MIT): 8 summary tools.
  Returns serial numbers, defaults to the first active profile and prompts for a UARS review.

Neither decodes `event_data`, so neither can answer "what was the pressure when the central
apneas happened?", and neither says that `leak_total_*` is unintentional leak.

## Open questions

- Profile scope: one machine or every CPAP machine in the period? Settings history only makes
  sense per machine.
- Oximetry: include when present (two columns now); fuller oximetry summaries need a decision.
- Translation: the prompt text in the user's language, or always English? Most AI services
  answer in the prompt's language.
- Whether to ship the "Event context" block at all, or keep the prompt to SQL-only data.
