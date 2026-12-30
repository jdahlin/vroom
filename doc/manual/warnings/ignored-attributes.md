# Attribute in the wrong place: `-Wignored-attributes`

`v++` knows this attribute, but it can't be used on what you put it on, so it's ignored.

```cpp
void close_file(int *file);

__attribute__((cleanup(close_file))) int file = 3;
```

```console
$ v++ -c file.cpp
file.cpp:3:16: warning: 'cleanup' attribute only applies to local variables [-Wignored-attributes]
    3 | __attribute__((cleanup(close_file))) int file = 3;
      |                ^
1 warning generated.
```

`cleanup` runs a function when a local variable goes out of scope, and a global variable never does. Find out what the attribute is for, and move or remove it:

```cpp
void close_file(int *file);

void work() {
  __attribute__((cleanup(close_file))) int file = 3;
}
```

Other cases are an attribute after the class was already defined, and a processor name in `target` that `v++` doesn't know.

## Turn it on or off

It's on by default in C and C++. `-Wno-ignored-attributes` turns it off.
