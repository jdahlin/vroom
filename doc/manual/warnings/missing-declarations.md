# Declaration that declares nothing: `-Wmissing-declarations`

You've written a declaration without a name, so it declares nothing.

```cpp
int;
int total;
```

```console
$ v++ -c counter.cpp
counter.cpp:1:1: warning: declaration does not declare anything [-Wmissing-declarations]
    1 | int;
      | ^
1 warning generated.
```

A name was probably deleted or forgotten. Add it, or remove the line:

```cpp
int count;
int total;
```

## Turn it on or off

In C++, it's on by default. `-Wno-missing-declarations` turns it off. In C, `v++` doesn't give it.
