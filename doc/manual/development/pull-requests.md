# Pull requests

This page is about what happens between your first commit and `main`.

## Install the checks

```sh
pre-commit install
```

You need the Python package `pre-commit`. From then on, each commit formats the files that you changed, and checks them. If a check changes a file, there's no commit yet: look at the change, stage it, and commit again.

## Commit and open it

Make a commit for each finished step. The message says what changed and how you know that it works.

The base is always `main`, also when your change needs another pull request that isn't merged. Write "On top of" and its number in the description.

## Tests that run

| When | What runs |
| --- | --- |
| On a pull request | builds with clang and GCC, the tests that don't depend on a processor, most tests on arm64, and a build on Windows |
| On a pull request that changes `vir/`, `arch/`, or `codegen/` | also the tests on x86-64, and each pass against VIR's interpreter |
| On a pull request that changes only documentation | the website and Vale |
| After it's merged | everything, with macOS, Windows, WebAssembly, musl, and the sanitizers |
| Every night | all programs at every level on every target, the projects in `packages/`, and new random programs |

To run the same tests as one of the jobs, use its preset:

```sh
cd src && cmake --workflow --preset x86
```

The jobs are in `.github/workflows/`: `premerge.yml`, `postmerge.yml`, `macos.yml`, and `nightly.yml`. A new job for pull requests also goes in the list `needs` of the job `required`. A new test that's fast and needs only the repository goes in `src/ci-tests.cmake`.

The jobs for MinGW, in `win64.yml`, are turned off for now.

You can start the nightly tests by hand:

```sh
gh workflow run nightly.yml -f only=random -f seed=7
```

## Merge it

`main` takes only pull requests, and the check `required` has to pass. This merges when it does:

```sh
gh pr merge 1825 --merge --auto
```

Your change can still break something that only runs afterwards. Look at `postmerge.yml` and `macos.yml` when it's in. If it broke something, fix it with a new pull request.

## Review comments

Read all comments before you merge, and handle them together. Check each one against the code first, or against clang when it's about behavior, since the reviewer can be wrong.

| Comment | What to do |
| --- | --- |
| A real bug, a crash, a missed error, or a page that's no longer true | fix it here, with a test |
| Against the [rules for the code](code.md), or away from what clang does | decline, with the reason in one line |
| Style that a check already decides, or a refactoring for later needs | decline |
| Right, but about something else | [write an issue](issues.md), and link to it |

Close each thread when you've pushed the fix or answered.
