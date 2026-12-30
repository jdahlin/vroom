# Color: `-fdiagnostics-color`

`v++` uses color when it writes to a terminal, and none when the output goes to a file or another program. `-fdiagnostics-color` overrides that with `always`, `never`, or `auto`.

You need `always` when something sits between `v++` and your terminal but passes color on. Build tools and CI systems do that:

```sh
v++ -fdiagnostics-color=always -c main.cpp
```

`-fcolor-diagnostics` and `-fno-color-diagnostics` are the older names for `always` and `never`.
