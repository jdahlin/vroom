# Structure declared in a parameter list: `-Wvisibility`

The first time you mention a structure is in a list of parameters. C then creates a new type that exists only inside that declaration, and no caller can ever pass one.

```c
void draw(struct Shape *shape);
```

```console
$ v++ -x c -c draw.c
draw.c:1:18: warning: declaration of 'struct Shape' will not be visible outside of this function [-Wvisibility]
    1 | void draw(struct Shape *shape);
      |                  ^
1 warning generated.
```

Later you get an error about incompatible pointers between two types that look the same. Declare the structure first:

```c
struct Shape;
void draw(struct Shape *shape);
```

Usually it's enough to include the header that defines it, or to change the order of two includes.

## Turn it on or off

In C, it's on by default. `-Wno-visibility` turns it off.
