# Unknown attribute: `-Wunknown-attributes`

You use an attribute that `v++` doesn't know, so it's ignored.

```c
__attribute__((noretrun)) void fail(void);
```

```console
$ v++ -x c -c error.c
error.c:1:16: warning: unknown attribute 'noretrun' ignored; did you mean 'noreturn'? [-Wunknown-attributes]
    1 | __attribute__((noretrun)) void fail(void);
      |                ^~~~~~~~
      |                noreturn
1 warning generated.
```

For a misspelled one, the message suggests the name that you probably meant:

```c
__attribute__((noreturn)) void fail(void);
```

If the attribute is for another compiler, hide it in a macro. `__has_attribute(name)` tells you if it's known.

## Limits

In C++, `v++` ignores an unknown attribute without telling you. The one exception is attributes for WebAssembly when you compile for another system.

## Turn it on or off

In C, it's on by default. `-Wno-unknown-attributes` turns it off.
