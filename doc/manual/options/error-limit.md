# Number of errors: `-ferror-limit`

`-ferror-limit=N` stops after `N` errors. After a missing header, the first message is often the only one that matters, and the rest follow from it.

```sh
v++ -x c -ferror-limit=1 -c main.c
```

In C, the limit is 20 unless you say otherwise, and 0 means no limit. In C++, `v++` accepts the option but always shows every error. To see only the start, pipe the messages through `head`:

```sh
v++ -c main.cpp 2>&1 | head -20
```
