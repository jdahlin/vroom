# Old way to write parameters: `-Wdeprecated-non-prototype`

You define a function in C's oldest style, with the types of the parameters after the parentheses. C23 has removed it.

```c
int add(a, b)
  int a;
  int b;
{
  return a + b;
}
```

```console
$ v++ -x c -c add.c
add.c:1:5: warning: a function definition without a prototype is deprecated in all versions of C and is not supported in C23 [-Wdeprecated-non-prototype]
    1 | int add(a, b)
      |     ^
1 warning generated.
```

With this style, the compiler doesn't check the arguments in calls, so `add(1)` compiles. Move the types inside:

```c
int add(int a, int b) {
  return a + b;
}
```

The two forms of `add` don't pass a `float` or `char` the same way, so change the declarations in headers too.

## Turn it on or off

In C, it's on by default. `-Wno-deprecated-non-prototype` turns it off.
