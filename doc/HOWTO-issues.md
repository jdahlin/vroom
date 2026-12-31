# Writing an issue

Open work is in GitHub issues, written so that someone who has read nothing else can act on
them.  The forms are in `.github/ISSUE_TEMPLATE/`; `gh issue create` does not apply them, so
follow #1825: the problem and why it matters, an example, **Today**, **Done when**, **Context**.
Labels: `bug` or `enhancement`, and one `area: ` label (`gh label list`).

Findings go to issues, not to a Markdown file: no `TODO.md`, `doc/REVIEW-*.md`, notes
or list of what is left.  A review's findings are one issue each.  A `doc/PLAN-*.md` is for the
design of larger work and links the issues of its steps.

## Mark the place in the code

Where the gap has a place in the code, mark it there, with the issue and why the code is as it is:
```cpp
// TODO: #12345 the count wraps from 65,280 sections; needs SHT_SYMTAB_SHNDX
```
- One comment, where the fix would go, instead of one at every place that is affected.
- No `TODO` without an issue, and none where the code shows nothing (a missing feature with no
  place yet).
- The fix removes the comment: `git grep '#12345'` before closing.

## Before filing

- Reproduce it on current main.  If you only read the code, write "By reading, not
  reproduced" under **Today**.
- Search open and closed issues (`gh issue list --state all --search "WORDS"`).  Add a new
  case to the issue that has the problem instead of opening a second one.
- A gap you can fix in the change you are making: fix it instead of filing it.

## Writing: do this instead of that

- One problem per issue, instead of a list of what a review found.
- A title with the symptom (`v++ x.cpp -o /dev/null fails`), instead of the function to change
  or an internal number (`R24-18`).
- The smallest program that shows it, instead of a paragraph that describes it.
- The exact message, value or number, with the commit and target, instead of "seems wrong" or
  "much slower".
- What you ran and saw, instead of a guess at the cause.  A cause you have confirmed is one
  sentence with a link to the line, at a commit.
- A result that can be checked and the test that shows it, instead of steps for the fix.
- Links to the commit, PR, file or `[label]/paragraph`, instead of retelling them.
- Two or three sentences before the example, instead of a summary, background and conclusion.
  No headings, tables, emoji, praise or account of how you worked.

## Afterwards

- Correct the issue's text when a fact changes, instead of adding a comment.  Comment only
  with what a reader needs and the text cannot hold; never "looking into this", progress or
  a repeat of the PR.
- Labels: `bug` or `enhancement`.  Leave priority to triage, and give the effect (wrong code,
  crash, valid code refused) in the text, which triage goes by.
- The PR that fixes it says `Fixes #N`.  Close one by hand only with the commit that fixed it
  or the reason.
