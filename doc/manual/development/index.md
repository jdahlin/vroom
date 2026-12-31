# Working on vroom

vroom is open source under the MIT license, and the code is on [GitHub](https://github.com/jdahlin/vroom). These pages are for you if you want to change it: fix a bug, add an option, or teach the optimizer something new.

| Page | What you find there |
|---|---|
| [Build vroom](building.md) | Commands, variants, and options for the build |
| [Run the tests](testing.md) | How to run all tests, or only those that matter for your change |
| [Write a test](writing-tests.md) | A first test, and the rules for tests |
| [The source tree](source.md) | Which directory has what |
| [Specifications](specifications.md) | The standards that vroom follows, and how the code refers to them |

## From an idea to a pull request

1. Build vroom and see that the tests for the part you want to change pass.
2. Write a test that fails.
3. Make the change. Run the tests for that part again.
4. Install the checks that run on each commit, with `pre-commit install`. They format the code and look for common mistakes. You need the Python package `pre-commit`.
5. Open a pull request against `main`. The tests run there on Linux, macOS, and Windows.

When you aren't sure what the right behavior is, try clang. If `v++` and clang disagree about a valid program, it's usually `v++` that's wrong.

## Rules that surprise people

You'd otherwise learn these from a review:

- A test never runs clang. Its answers have been recorded and are in the repository.
- Tests aren't written in Python or shell. A test is a program that checks itself, and `vtest` runs it.
- The source uses only headers of the C++ library that never allocate memory. There's a vector, a hash table, and a buffer in `src/include/common/`.
- What the compiler can't handle has to be an error that says so.

[`AGENTS.md`](https://github.com/jdahlin/vroom/blob/main/AGENTS.md) has all of them, and [`STYLE.md`](https://github.com/jdahlin/vroom/blob/main/doc/STYLE.md) says how the code is written. To change these pages, read [`STYLE-docs.md`](https://github.com/jdahlin/vroom/blob/main/doc/STYLE-docs.md).
