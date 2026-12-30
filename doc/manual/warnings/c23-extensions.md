# Newer C than you asked for: `-Wc23-extensions`

You use a feature of C that's newer than the standard you compile for. `v++` accepts it, and tells you when you ask with `-pedantic`.

```c
unsigned mask = 0b1010;
```

```console
$ v++ -x c -std=c17 -pedantic -c mask.c
mask.c:1:17: warning: binary integer literals are a C23 extension [-Wc23-extensions]
    1 | unsigned mask = 0b1010;
      |                 ^
1 warning generated.
```

Compile for C23, or write the number as `0xa`:

```sh
v++ -x c -std=c23 -pedantic -c mask.c
```

`-Wc2y-extensions` is the name for features that are planned for the C after C23, such as `case 1 ... 5:`. No standard has those yet, so avoid them in code that has to last.

## Turn it on or off

In C, `-pedantic` turns it on. `-Wno-c23-extensions` turns it off. In C++, `v++` doesn't give it yet.
