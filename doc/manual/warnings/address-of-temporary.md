# Address of a temporary object: `-Waddress-of-temporary`

You take the address of an object that has no name and is destroyed at the end of the line. `v++` treats this as an error.

```cpp
struct Color { int r, g, b; };
void set_color(const Color *);

void draw() { set_color(&Color{255, 0, 0}); }
```

```console
$ v++ -c draw.cpp
draw.cpp:4:31: error: the address of an rvalue [expr.unary.op]
    4 | void draw() { set_color(&Color{255, 0, 0}); }
      |                               ^
1 error generated.
```

Give the object a name first:

```cpp
struct Color { int r, g, b; };
void set_color(const Color *);

void draw() {
  Color red{255, 0, 0};
  set_color(&red);
}
```

If the function is yours, a `const Color &` parameter is better still, since that accepts a temporary object directly.

C is different: there `&(struct Color){255, 0, 0}` is fine, and the object lives until the end of the block.

## Turn it on or off

In C++, it's an error by default. `-Wno-error=address-of-temporary` makes it a warning. `-Wno-address-of-temporary` accepts the code without a word.
