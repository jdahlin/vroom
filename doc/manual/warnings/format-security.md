# Format string from a variable: `-Wformat-security`

You pass a variable to `printf` as the format, with no other arguments.

```c
int printf(const char *format, ...);

void log_line(char *text) { printf(text); }
```

```console
$ v++ -x c -c log.c
log.c:3:36: warning: format string is not a string literal (potentially insecure) [-Wformat-security]
    3 | void log_line(char *text) { printf(text); }
      |                                    ^~~~
log.c:3:36: note: treat the string as an argument to avoid this
    3 | void log_line(char *text) { printf(text); }
      |                                    ^~~~
      |                                    "%s", 
1 warning generated.
```

If the text contains a `%`, `printf` looks for arguments that aren't there. When the text comes from a user or a network, an attacker can read memory that way, or even write to it. Print it as data instead:

```c
int printf(const char *format, ...);

void log_line(char *text) { printf("%s", text); }
```

## Turn it on or off

It's on by default, in C and C++. `-Wno-format-security` turns it off.
