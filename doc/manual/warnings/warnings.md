# Message from the source: `-W#warnings`

Somebody left you a message in the source with `#warning`.

```cpp
#ifndef BUFFER_SIZE
#warning "BUFFER_SIZE isn't set, using 512"
#define BUFFER_SIZE 512
#endif

char buffer[BUFFER_SIZE];
```

```console
$ v++ -c config.cpp
config.cpp:2:2: warning: "BUFFER_SIZE isn't set, using 512" [-W#warnings]
    2 | #warning "BUFFER_SIZE isn't set, using 512"
      |  ^
1 warning generated.
```

Do what it asks. Here, you can choose the size yourself:

```sh
v++ -DBUFFER_SIZE=4096 -c config.cpp
```

The name begins with `#`, which a shell can read as the start of a comment, so put quotes around `'-Wno-#warnings'`. `v++` obeys that option but also complains that it doesn't know the name. Add `-Wno-unknown-warning-option` to avoid the complaint.

`#pragma message("text")` gives a message in the same way. In C++, its name is `-W#pragma-messages`.

## Turn it on or off

It's on by default in C and C++. `'-Wno-#warnings'` turns it off.
