# Declaration without a type: `-Wimplicit-int`

You've left out a type, and very old C took that to mean `int`.

```c
static count;
```

```console
$ v++ -x c -c count.c
count.c:1:8: error: type specifier missing, defaults to 'int'; ISO C99 and later do not support implicit int [-Wimplicit-int]
    1 | static count;
      |        ^
1 error generated.
```

Write the type:

```c
static int count;
```

Sometimes the cause is a spelling mistake in a macro or a type name earlier on the line. `-std=c89` allows it, for old programs, and says nothing unless you ask for `-Wimplicit-int`.

## Turn it on or off

In C, it's an error by default. `-Wno-error=implicit-int` makes it a warning. `-Wno-implicit-int` accepts the code without a word.
