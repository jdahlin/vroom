# Class named inside itself: `-Winjected-class-name`

You've written a class name twice, as in `Point::Point`. In that place, C++ takes it to mean the constructor and not the type.

```cpp
struct Point { int x, y; };

typename Point::Point origin;
```

```console
$ v++ -c origin.cpp
origin.cpp:3:17: warning: ISO C++ specifies that qualified reference to 'Point' is a constructor name rather than a type in this context, despite preceding 'typename' keyword [-Winjected-class-name]
    3 | typename Point::Point origin;
      |                 ^
1 warning generated.
```

Because of `typename`, `v++` accepts it as the type. Without that word, it's an error. Write the name once:

```cpp
struct Point { int x, y; };

Point origin;
```

## Turn it on or off

In C++, it's on by default. `-Wno-injected-class-name` turns it off.
