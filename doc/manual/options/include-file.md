# A header for every file: `-include`

`-include FILE` reads a header before the source, as if its first line were `#include "FILE"`. Projects use it for a configuration header that every file needs.

```sh
v++ -include config.h -c main.cpp
```

`-imacros FILE` keeps only the macros from the header and drops its declarations.

Someone who reads your source can't see that the header is there, and an editor may not know either. An ordinary `#include` is clearer when you're free to add one.
