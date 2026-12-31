# Oldest macOS: `-mmacos-version-min`

`-mmacos-version-min=VERSION` says which version of macOS the program has to run on. Apple's headers then mark newer functions as unavailable, and the linker records the version in the program.

```sh
v++ -mmacos-version-min=13.0 main.cpp -o main
```

You can also put it in the target, as in `--target=arm64-apple-macos13`. If you give both and they differ, the target's version counts and `v++` warns.

`-arch arm64` chooses the processor; it's the only one that `v++` supports on macOS.
