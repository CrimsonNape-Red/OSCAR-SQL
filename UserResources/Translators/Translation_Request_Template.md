# Translation request email template

Template for asking a volunteer translator to review a language file before a release.
Since 2.2.0, every string has an AI-drafted translation, so translators review and
approve or correct the drafts instead of translating from scratch.

## Filling in the placeholders

| Placeholder | Where to get it |
|---|---|
| `[version]` | The upcoming release, e.g. 2.2.0. |
| `[Language]` | The language name in English, e.g. Polish. |
| `[file]` | The `.ts` file name in `Translations/`, e.g. `Polski.pl.ts`. |
| `[unfinished]` | Count of `type="unfinished"` entries in the file. |
| `[total]` | Count of `<message` entries minus the `obsolete` and `vanished` ones. |
| `[upload link]` | The Dropbox file-request link for the Translations folder (kept out of the repo). |

Example counts (Git Bash, from the repository root):

```sh
f=Translations/Polski.pl.ts
grep -c 'type="unfinished"' $f
echo $(( $(grep -c '<message' $f) - $(grep -cE 'type="(obsolete|vanished)"' $f) ))
```

## Email

**Subject:** OSCAR [version]: [Language] translation ready for review

Hi [name],

OSCAR [version] is coming up, and the [Language] translation needs your help, though not
in the way it used to.

**What's different this time:** every string now has a translation, drafted by AI. We're
no longer asking you to translate from scratch. We need a native speaker to review the
drafts and either approve or correct each one. AI does a decent job, but it gets tone,
idiom and medical or technical terms wrong often enough that every string still needs a
human check.

**What to do:**

1. Get the current file from the Seeker4 repository rather than any copy you already have:
   https://gitlab.com/Seeker4/OSCAR-code/-/raw/master/Translations/[file]
2. Open it in Qt Linguist. The [unfinished] strings that need review (out of [total]) are
   marked unfinished, with the AI draft already filled in.
3. For each one, either approve the draft as it is or correct it, then mark it done
   (Ctrl+Enter). Please also check plural forms and that placeholders such as `%1`
   survive intact.
4. Upload the finished file here:
   [upload link]

If you can send it in about a week, it'll make the [version] release. If you can't get
through all of it by then, send what you have. Reviewed strings are kept, and the rest can
wait for the next round.

Thanks for keeping OSCAR in [Language]!

[your name]
