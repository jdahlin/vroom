# Integer constant loses digits as a float: `-Wimplicit-const-int-float-conversion`

You've converted a large integer constant to a floating-point type that can't hold all its digits.

```cpp
float ticks = 16777217;
```

```console
$ v++ -c ticks.cpp
ticks.cpp:1:15: warning: implicit conversion from 'int' to 'float' changes value from 16777217 to 16777216 [-Wimplicit-const-int-float-conversion]
    1 | float ticks = 16777217;
      |               ^
1 warning generated.
```

A `float` keeps about seven decimal digits. Beyond 16,777,216, it can't represent every whole number, so this one becomes its neighbor. A `double` is exact for whole numbers up to about 9,000,000,000,000,000:

```cpp
double ticks = 16777217;
```

If the rounded value is fine, write it with a cast, or write the number that the variable gets.

## Turn it on or off

In C++, it's on by default. `-Wno-implicit-const-int-float-conversion` turns it off. In C, `v++` doesn't give it.
