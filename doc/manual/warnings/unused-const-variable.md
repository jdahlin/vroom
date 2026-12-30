# Constant never used: `-Wunused-const-variable`

You've defined a constant that's private to the file, and nothing in the file uses it.

```c
static const int retry_limit = 3;

int should_retry(int attempt) { return attempt < 5; }
```

```console
$ v++ -x c -Wall -c retry.c
retry.c:1:18: warning: unused variable 'retry_limit' [-Wunused-const-variable]
    1 | static const int retry_limit = 3;
      |                  ^~~~~~~~~~~
1 warning generated.
```

Check whether somebody wrote the number by hand where the constant belongs, as here:

```c
static const int retry_limit = 3;

int should_retry(int attempt) { return attempt < retry_limit; }
```

Otherwise, delete it. If the constant is for other files, remove `static` and declare it in a header.

## Turn it on or off

In C, `-Wall` turns it on, or `-Wunused-const-variable` alone. `-Wno-unused-const-variable` turns it off. In C++, `v++` doesn't give it yet.
