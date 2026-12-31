# Test for messages: `-verify`

`-verify` compares the messages with comments in the source, and fails if they differ. It's for testing code that shouldn't compile, such as a library that rejects wrong use of a template.

```cpp
int f() { return x; } // expected-error {{undeclared}}
```

```sh
v++ -verify -fsyntax-only test.cpp
```

The command succeeds, because the error is there and has the word `undeclared` in it. If the error went away, or another turned up, it would fail and tell you which.

Use `expected-warning` and `expected-note` in the same way. A file that should give no messages needs the comment `// expected-no-diagnostics`.

`-verify=NAME` looks for `NAME-error` instead of `expected-error`, so that one file can hold what to expect from different options. `-verify-ignore-unexpected=note` allows notes that no comment mentions.
