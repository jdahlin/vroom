# Rules for the code

vroom is written in C++23, but parts of it look unusual. This page explains the rules behind that. A few of them are checked when you commit, so you'd run into them anyway.

[The style guide](https://github.com/jdahlin/vroom/blob/main/doc/STYLE.md) has the rest, such as how things are named and what a comment should say.

## No containers from the standard library

A compiler makes millions of small objects and throws them all away together. The standard containers allocate each one by itself, and that costs more time than the actual work. So vroom has [its own](https://github.com/jdahlin/vroom/tree/main/src/include/common): a vector, a hash table, and a text buffer. They have the same names and functions as the standard ones where that makes sense.

If one of them can't do what you need, extend it instead of writing another.

The parts of the standard library that never allocate are fine, such as `std::string_view` and most of the algorithms. The commit check tells you if you've picked one that isn't, and [these notes](https://github.com/jdahlin/vroom/blob/main/doc/RESEARCH-std-freestanding.md) say why.

## Modules know only what's below them

[The parser](https://github.com/jdahlin/vroom/tree/main/src/frontend/cplusplus/parser) doesn't know that [the analysis](https://github.com/jdahlin/vroom/tree/main/src/frontend/cplusplus/sema) exists, and [the optimizer](https://github.com/jdahlin/vroom/tree/main/src/vir) doesn't know about C++. That keeps each part small enough to understand and to test alone. A commit that breaks this is refused.

The same idea decides where a file goes. Code for one processor stays in that processor's directory, and code for one operating system in that system's. Only [one module](https://github.com/jdahlin/vroom/tree/main/src/port) reads files and starts threads. [The source tree](source.md) shows them all.

## Errors instead of guesses

If the compiler meets something that it can't handle, it says so and stops. It never tries another way, or makes code that might be right. An error costs the user a minute. A wrong program can cost days.

## Options instead of environment variables

An environment variable is invisible. When a build goes wrong, nobody sees that it was set. Anything you can switch is therefore an option, and that includes output that only developers want:

```sh
v++ -fsyntax-only -fcxx-dump=help main.cpp
```

`vtest --check environment` refuses a variable that the code or the build didn't read before.

## Numbers for anything about speed

Measure before and after, and put both numbers in the pull request. A change that should be faster often isn't.

## Don't copy the standards

You can point to a paragraph of the C++ standard, or quote a sentence from it. Its license doesn't allow more than that, and neither does the one for the C++ ABI. [Specifications](specifications.md) says how to refer to them.
