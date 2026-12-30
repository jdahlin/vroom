# `_ExtInt`: `-Wdeprecated-type`

You use `_ExtInt`, clang's first name for integers with any number of bits. C23 has them under the name `_BitInt`.

```c
_ExtInt(24) mask;
```

```console
$ v++ -x c -c mask.c
mask.c:1:1: warning: '_ExtInt' is deprecated; use '_BitInt' instead [-Wdeprecated-type]
    1 | _ExtInt(24) mask;
      | ^
1 warning generated.
```

```c
_BitInt(24) mask;
```

In C++, `v++` doesn't accept the old name.

## Turn it on or off

In C, it's on by default. `-Wno-deprecated-type` turns it off.
