# Precompiled headers: `-emit-pch` and `-include-pch`

`-emit-pch` prepares a header, and `-include-pch` starts a source file with the result. The options are there so that projects which use precompiled headers build with `v++`.

```sh
v++ -emit-pch all.h -o all.pch
v++ -include-pch all.pch -c main.cpp
```

With `v++`, this doesn't make your build faster. The `.pch` file only records how to read the header again. A small file with ten large standard headers took 0.25 seconds either way. To save time on headers, try [vbuild](../vbuild.md).

Both commands need the same `-std` and similar options, and you get an error if they differ. You also get one if the header has changed since. `-fpch-validate-input-files-content` looks at the content instead of the date, for a build where dates can't be trusted, and `-fno-validate-pch` skips the check. `-ignore-pch` compiles as if there were no `-include-pch`, so the source has to include what it needs.

`-include all.h` uses `all.h.pch` or `all.h.gch` if there is one beside the header, as with clang. Only the first `-include` does this. For a later one, you get a warning. A file that another compiler made is left alone, and the header is read instead.

The source can be a module unit, starting with `module;` or `export module`. The header then counts as part of the global module fragment. With `-include`, a header that declares anything can't come before a module unit.
