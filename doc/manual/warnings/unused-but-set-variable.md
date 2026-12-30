# Variable set but never read: `-Wunused-but-set-variable`

You give a variable a value, but nothing ever reads it.

```c
int read_block(char *buffer);

void load(char *buffer) {
  int result;
  result = read_block(buffer);
}
```

```console
$ v++ -x c -Wall -c load.c
load.c:4:7: warning: variable 'result' set but not used [-Wunused-but-set-variable]
    4 |   int result;
      |       ^
1 warning generated.
```

A forgotten check is a common cause. The function returns something, you saved it, and then nobody looked:

```c
int read_block(char *buffer);

int load(char *buffer) {
  int result;
  result = read_block(buffer);
  return result;
}
```

If you don't need the value, delete the variable. If you only need it in an `assert`, which disappears in a release build, add `(void)result;`.

A variable that you never use at all has its own warning, [`-Wunused-variable`](unused-variable.md).

## Turn it on or off

In C, `-Wall` turns it on, or `-Wunused-but-set-variable` alone. `-Wno-unused-but-set-variable` turns it off. In C++, `v++` doesn't give it yet.
