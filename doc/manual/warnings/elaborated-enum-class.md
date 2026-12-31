# `enum class` where only `enum` fits: `-Welaborated-enum-class`

You use an enumeration that exists, and write `enum class` before its name.

```cpp
enum class Color { red, green };

enum class Color favorite = Color::red;
```

```console
$ v++ -c color.cpp
color.cpp:3:6: error: reference to enumeration must use 'enum' not 'enum class' [dcl.type.elab]
    3 | enum class Color favorite = Color::red;
      |      ^
1 error generated.
```

`class` belongs only where you define the enumeration. The name alone is enough here:

```cpp
enum class Color { red, green };

Color favorite = Color::red;
```

If you do need a word before it, because a variable has the same name, it's `enum`.

## Turn it on or off

In C++, it's an error by default, and the message shows the section of the standard and not the name of the warning. `-Wno-error=elaborated-enum-class` makes it a warning. `-Wno-elaborated-enum-class` accepts the code without a word.
