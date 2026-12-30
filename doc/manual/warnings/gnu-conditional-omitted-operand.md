# GNU extensions in C: `-Wgnu-conditional-omitted-operand`

You use something that GCC added to C. `v++` and clang accept it, and the standard doesn't.

```c
int pick(int chosen) { return chosen ?: 10; }
```

```console
$ v++ -x c -pedantic -c pick.c
pick.c:1:39: warning: use of GNU ?: conditional expression extension, omitting middle operand [-Wgnu-conditional-omitted-operand]
    1 | int pick(int chosen) { return chosen ?: 10; }
      |                                       ^
1 warning generated.
```

If your code has to compile elsewhere, write it in standard C:

```c
int pick(int chosen) { return chosen ? chosen : 10; }
```

Each extension has its own name, so you can allow the ones you use and still hear about the rest:

| Warning | Reports |
| --- | --- |
| `-Wgnu-conditional-omitted-operand` | `a ?: b` |
| `-Wgnu-statement-expression` | `({ ... })`, a block used as a value |
| `-Wgnu-statement-expression-from-macro-expansion` | the same, when it comes from a macro |
| `-Wgnu-label-as-value` | `&&label` and `goto *p` |
| `-Wgnu-pointer-arith` | adding to a `void *` |
| `-Wpointer-arith` | `sizeof(void)` and `_Alignof(void)` |
| `-Wgnu-empty-struct` | a structure without members |
| `-Wzero-length-array` | an array of size 0 |
| `-Wgnu-compound-literal-initializer` | an array initialized from a compound literal |
| `-Wlanguage-extension-token` | `typeof` before C23, `asm`, and similar words |

The Linux kernel uses all of these, so `-pedantic` isn't useful there. In C++, `v++` accepts most of them without a warning.

## Turn it on or off

In C, `-pedantic` turns it on. `-Wno-gnu-conditional-omitted-operand` turns it off. In C++, `v++` doesn't give it yet.
