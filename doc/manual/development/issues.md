# Report and pick issues

What's left to do is in the [issues on GitHub](https://github.com/jdahlin/vroom/issues). Write each one for somebody who has read nothing else. If you only want to report a bug in vroom, [Known problems and reporting bugs](../problems.md) is shorter.

## Before you write one

- Try it with the current `main`. If you've only read the code, say so: "By reading, not reproduced."
- Search the open and closed issues. If your case belongs to one that exists, add it there.
- If you can fix it in the change that you're making, do that instead.

## What's in it

[Issue 1825](https://github.com/jdahlin/vroom/issues/1825) is a good model. It has these parts:

1. The problem and why it matters, in two or three sentences.
2. The smallest program that shows it.
3. Under **Today**, what you ran, and the exact message or value, with the commit and the target.
4. Under **Done when**, a result that somebody can check, and the test that shows it.
5. Under **Context**, links to the commit, the file, or the section of the standard.

The forms on GitHub ask for the same things. `gh issue create` doesn't show them.

Keep to one problem in each issue. The title says what goes wrong, as in `v++ x.cpp -o /dev/null fails`, and not which function to change. Leave out guesses at the cause. If you've confirmed the cause, one sentence with a link to the line is enough.

Give it the label `bug` or `enhancement`, and one label that starts with `area:`. Say what the effect is: wrong code, a crash, or a valid program that's refused.

## Afterwards

If a fact changes, correct the text of the issue instead of adding a comment. Comments about progress don't help the next reader.

The pull request that solves it says `Fixes #1825`. If you close an issue by hand, name the commit that fixed it, or the reason.

## In the code

Where the code shows the gap, leave a comment with the issue's number:

```cpp
// TODO: #12345 the count wraps from 65,280 sections; needs SHT_SYMTAB_SHNDX
```

Write it once, where the fix would go. The fix takes it away again, so run `git grep '#12345'` before you close the issue. Don't write a `TODO` without an issue.

A plan for larger work is a document, `doc/PLAN-NAME.md`, that links to the issues for its steps. It's deleted when the work is done.
