# Headers and libraries of another system: `--sysroot`

`--sysroot=DIR` treats `DIR` as the root of the file system when `v++` looks for headers and libraries. `/usr/include` then means `DIR/usr/include`.

```sh
v++ --target=aarch64-linux-gnu --sysroot=/srv/arm64-root main.cpp -o main
```

The directory is usually a copy of the other system's `/usr` and `/lib`. A container image or an unpacked disk image works well.

It also helps when you compile for your own system: with an older system's files, you get a program that runs there too.

Your own `-I` and `-L` directories aren't affected. If you see `'iostream' file not found`, the directory has no C++ library in it. [`-v`](show-steps.md) prints where `v++` looked.

`-isysroot DIR` is the same option under the name used on macOS.
