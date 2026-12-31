# Where headers are: `-I` and `-isystem`

`-I DIR` adds a directory to look for headers in. You can use it as often as you like, and `v++` searches them in order, before the system's own.

```sh
v++ -I include -isystem third_party/include main.cpp -o main
```

Use `-isystem` for headers that aren't yours. `v++` gives no warnings for what's in them, so you can turn on all the warnings you want for your own code.

| Option | Searched for | When |
| --- | --- | --- |
| `-iquote DIR` | `#include "..."` only | first |
| `-I DIR` | all headers | before the system |
| `-isystem DIR` | all headers | after `-I`, before the system |
| `-cxx-isystem DIR` | all headers, in C++ files | with `-isystem` |
| `-iwithsysroot DIR` | all headers | as `-isystem`, for `DIR` below the [sysroot](sysroot.md) |
| `-idirafter DIR` | all headers | after the system |

A header in quotation marks is first looked for next to the file that includes it, without any option.

If you get the wrong header, [`-v`](show-steps.md) prints the search order and [`-H`](list-headers.md) prints the headers that were found.

`--embed-dir=DIR` does the same for files that you read with `#embed`.
