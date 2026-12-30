# Text that isn't UTF-8: `-Winvalid-source-encoding`

Your source file has a text with bytes that aren't valid UTF-8. `v++` reads all files as UTF-8.

```console
$ v++ -c menu.cpp
menu.cpp:1:23: warning: illegal character encoding in string literal [-Winvalid-source-encoding]
```

An older editor probably saved the file in another encoding, such as Latin-1. The bytes go into the program unchanged, and the letter shows wrong on most systems. Convert the file:

```sh
iconv -f ISO-8859-1 -t UTF-8 menu.cpp -o menu-utf8.cpp
```

If you want exactly those bytes, write them as numbers, for example `"caf\xe9"`.

`-Winvalid-utf8` is the same for comments, where it does no harm. You have to ask for that with `-pedantic`, and it also works in C.

## Turn it on or off

In C++, it's on by default. `-Wno-invalid-source-encoding` turns it off. In C, `v++` doesn't give it.
