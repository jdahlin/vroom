# Style for documentation

The manual is for people who want to compile something with vroom. Write what you'd tell a colleague at the next desk: what to do, what happens, and what to watch out for.

We follow [Google's developer documentation style guide](https://developers.google.com/style). Read its [highlights page](https://developers.google.com/style/highlights) once. This page has the parts that matter most here, and where we differ. For comments and code, see [STYLE.md](STYLE.md).

## Before you write

Decide what the reader is trying to do, and put that in the first sentence. A page is one of three kinds, and mixing them is the most common way to make one hard to read:

- A guide takes the reader through a task, step by step, with commands that work when pasted.
- A reference is for looking things up. Tables belong here.
- An explanation says how something works and why. It's made of paragraphs.

Run every command you write down, and paste the real output.

## Write

- Talk to the reader as "you" and use the present tense and the active voice.
- Use whole sentences. A sentence that has lost its verb to save space is harder to read, not shorter.
- Put the condition first: "To link a shared library, add `-shared`" tells the reader whether to read on.
- Use contractions. "Doesn't" is how people talk.
- Give the reason when it isn't obvious. "Use `-x c`, because `v++` reads a `.c` file as C++" is worth the extra words.
- Say what doesn't work, and what to do instead.
- Vary the length of your sentences. Read the page aloud, and rewrite what you stumble over.

## Pages for options and warnings

Each option or warning worth explaining has its own page. Closely related ones share a page, as `-g` and `-gdwarf-4` do.

A page for an option says in its first sentence what the option does for the reader. Then comes a small program where the option makes a visible difference, with the commands and their real output, and advice on when to use it. End with what `v++` doesn't do yet.

A page for a warning starts with what the reader has done. Show the code and the message, explain what goes wrong when the program runs, and show the fix. Say how to keep the code when it's intended, and last how to turn the warning on or off. Check C and C++ separately, since `v++` often has a warning in only one of them.

[The stack protector](manual/options/stack-protector.md) and [the unused variable](manual/warnings/unused-variable.md) are good models.

## Format

Start with paragraphs. Use a list for things that really are a list, a numbered list for steps, and a table when the reader compares rows. Two items are a sentence.

A diagram helps when the reader has to picture something: memory, an order of steps, or a before and after. Say in the text what it shows, since not everyone can see it. [The website's README](manual/README.md) says how to add one.

Headings are in sentence case and say what the section helps with. Keep bold for the rare word a reader must not miss. 

Use `code` for what the reader types or sees on the screen: a command, an option, a line of a program. Don't use it to point at things. A sentence full of paths looks like noise, and the reader still doesn't know what's in the files. Say what the thing is, and link to it:

| Instead of | Write |
| --- | --- |
| "a row in `codegen/vir/pass-table.cpp`" | "a row in [the table of passes](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp)" |
| "update `options.md`" | "add it to [the list of options](manual/options.md)" |

## Show VIR, not assembly code

When an example shows what `v++` makes of some code, show it in [VIR](manual/vir/index.md). It looks nearly the same for every processor, and it's the form that the pages about [optimization passes](manual/passes.md) use. [Print it](manual/vir/tools.md) with `-fvir-dump-after=cold-blocks`, the last pass, and highlight the lines that the text is about. If the function is long, show only the blocks that matter.

Use assembly code only where the page is about it, such as the one for [`-S`](manual/options/assembly.md). If something happens after VIR, for example when registers are chosen, describe it in words.

## Leave out our own work

How we tested something, when, and in which pull request belongs in the pull request, or in [STATUS.md](STATUS.md). The reader needs the result. Give a date or a version only when the result depends on it, as a benchmark does.

## Text that sounds generated

Much of our text is written with an AI's help, and readers notice. Wikipedia's editors keep a list of the [signs of AI writing](https://en.wikipedia.org/wiki/Wikipedia:Signs_of_AI_writing). These are the ones to look for here:

<!-- vale off -->

| Instead of | Write |
| --- | --- |
| "`vlink` serves as the linker" | "`vlink` is the linker" |
| "vroom is not just a compiler, but a complete toolchain" | "vroom has a compiler, an assembler, and a linker" |
| "a robust, seamless, and comprehensive solution" | what it does |
| "It's worth noting that `-g1` is the same as `-g`" | "`-g1` is the same as `-g`" |
| "This makes builds faster, highlighting the value of sharing headers" | "This makes builds faster" |
| "**Windows:** compiles, no linking yet" | "On Windows you can compile, but you need Microsoft's linker to make a program." |
| three adjectives or examples every time | as many as there are |
| a closing paragraph that repeats the page | nothing |

<!-- vale on -->

A page can avoid all of these and still say nothing. If a paragraph doesn't help the reader do or understand something, delete it.

## Check it

[Vale](https://vale.sh) checks the manual against Google's rules and our own, which are in `.vale/styles/vroom/`. CI runs it, and so does the pre-commit hook. Install Vale, then run this from the top of the repository:

```sh
vale sync
vale doc/manual doc/index.md doc/STYLE-docs.md
```

Fix the text when a rule is right. When a rule is wrong for us, change it in `.vale.ini`, so that it's off for everyone. When you've passed Vale, read the page once more yourself, since Vale can't tell whether it makes sense.

Google's guide is licensed under [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/), and parts of this page are adapted from it.
