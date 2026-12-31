# Headers as they're read: `-H`

`-H` prints each header when `v++` opens it, with one dot per level. Use it to find out why a header is included, or why a file takes long to compile.

```console
$ v++ -H -c main.cpp
. ./app.h
.. ./config.h
```

Here `main.cpp` includes `app.h`, which includes `config.h`.

A header that's included a second time doesn't show, because its guard makes `v++` skip it. Add `-fshow-skipped-includes` to see those too.
