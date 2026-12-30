# Trigraphs: `-trigraphs`

Trigraphs are three-character codes from the days when some keyboards lacked `[`, `#`, or `|`. `??(` means `[`, for example. `-trigraphs` makes `v++` understand them.

```cpp
int a??(3??) = {1};
```

You only need this for very old source. C++17 and C23 removed trigraphs, and they're off by default in every edition because they can surprise you inside a string such as `"What??!"`. An option for an exact older standard, such as `-std=c++14`, also turns them on.
