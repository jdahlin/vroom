# Report and pick issues

Everything that's left to do is an [issue on GitHub](https://github.com/jdahlin/vroom/issues). This page is about writing one that somebody else can fix. If you only want to report a bug you ran into, [Known problems and reporting bugs](../problems.md) is shorter.

## Imagine a stranger

The person who picks up your issue may not know the code, and can't ask you what you meant. [Issue 1825](https://github.com/jdahlin/vroom/issues/1825) is a good one to copy.

Begin with what goes wrong and why it matters. Two or three sentences are enough. Then show the smallest program that has the problem. Making it small takes work, but it saves the next person more.

After that come three headings. Under Today, write the command that you ran and the exact message or number that you got, with the commit and the target. Under Done when, write how somebody can see that it's fixed. Under Context, link to what they'd want to look at.

Give the issue a title that says what the user sees. "`v++` crashes on an empty file" is better than the name of the function you suspect.

Resist guessing about the cause. A wrong guess sends people to the wrong place. If you're sure, link to the line.

Give it two [labels](https://github.com/jdahlin/vroom/labels): `bug` or `enhancement`, and the `area:` that it's about. The website has forms that remind you of all this. The command `gh issue create` skips them, so there you have to remember it yourself.

## Before you send it

Try it with the newest version. If you've only read the code, write "By reading, not reproduced" under Today. Search the closed issues too. If somebody has already reported it, add your example there.

One issue has one problem. If you've found five, write five. They'll be fixed by different people at different times. And if the problem is in a change that you're still working on, fix it there instead.

## While it's open

When you learn something new, change the text of the issue. Nobody wants to read twenty comments to find out what's still true.

You can point to the issue from the code, at the place where the fix would go:

```cpp
// TODO: #12345 the count wraps from 65,280 sections; needs SHT_SYMTAB_SHNDX
```

Remove the comment with the fix. If the pull request says `Fixes #12345`, GitHub closes the issue when it merges.
