# Pull requests

This page follows a change from your computer to the main branch.

## On your computer

Install the checks once. You need `pre-commit`, which is [a Python package](https://pre-commit.com):

```sh
pre-commit install
```

Each commit is then formatted and checked. If a check changes one of your files, the commit doesn't happen. Look at what it did, add the file again, and commit once more.

Small commits are easier to review than one large one. Say in the message what you changed and how you know it works.

## Open it

Open the pull request against the main branch, even if it builds on another one that isn't merged yet. Mention the other one in the description.

GitHub doesn't run every test at this point, since that would keep you waiting. It [builds vroom](https://github.com/jdahlin/vroom/blob/main/.github/workflows/premerge.yml) with clang, GCC, and Microsoft's compiler, and runs the tests most likely to find something. A change to machine code gets more tests, and a change to the manual only builds this website.

If a test fails there and you can't see why, run the same job at home:

```sh
cd src && cmake --workflow --preset x86
```

## Review

Read all the comments before you answer the first one. Reviewers can be wrong, so check each claim against the code.

Fix what's right. If a suggestion goes against [the rules for the code](code.md), say so in one line and move on. If it's a good idea about something else, [write an issue](issues.md) instead of making the pull request larger.

## Merging and after

GitHub can merge it for you when the required tests pass:

```sh
gh pr merge --merge --auto
```

[The rest of the tests](https://github.com/jdahlin/vroom/blob/main/.github/workflows/postmerge.yml) start when your change is in: macOS, all of Windows, WebAssembly, and the sanitizers. Look at [the results](https://github.com/jdahlin/vroom/actions) afterwards. If your change broke one, it's yours to fix.

Every night, [a longer run](https://github.com/jdahlin/vroom/blob/main/.github/workflows/nightly.yml) builds real projects and thousands of random programs.
