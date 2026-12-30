# Constant doesn't fit: `-Wconstant-conversion`

You've stored a constant in a type that's too small for it, so the variable gets a different value.

```cpp
unsigned char level = 300;
```

```console
$ v++ -c level.cpp
level.cpp:1:23: warning: implicit conversion from 'int' to 'unsigned char' changes value from 300 to 44 [-Wconstant-conversion]
    1 | unsigned char level = 300;
      |                       ^
1 warning generated.
```

An `unsigned char` holds 0 to 255. The compiler keeps the lowest eight bits of 300, and those make 44. The message tells you both numbers, which helps when you're hunting for where a strange value came from.

Usually the variable needs a larger type:

```cpp
int level = 300;
```

If you do want only the lowest bits, say so with a cast. That silences the warning, and the next reader can see that you meant it:

```cpp
unsigned char level = static_cast<unsigned char>(300);
```

Braces make the same mistake an error, because C++ doesn't allow a conversion that loses information there:

```cpp
unsigned char level{300};  // error
```

## Turn it on or off

This warning is on by default, in C and C++. `-Wno-constant-conversion` turns it off. It only looks at values the compiler knows; `v++` says nothing when you store an `int` variable in an `unsigned char`.
