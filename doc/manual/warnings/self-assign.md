# Variable assigned to itself: `-Wself-assign`

You've assigned a variable to itself, which does nothing.

```c
struct Point { int x, y; };

void move(struct Point *p, int x, int y) {
  p->x = x;
  y = y;
}
```

```console
$ v++ -x c -Wall -c point.c
point.c:5:5: warning: explicitly assigning value of variable of type 'int' to itself [-Wself-assign]
    5 |   y = y;
      |   ~ ^ ~
1 warning generated.
```

Here the `p->` is missing, so the point never gets its new `y`:

```c
struct Point { int x, y; };

void move(struct Point *p, int x, int y) {
  p->x = x;
  p->y = y;
}
```

Older code uses `y = y` to avoid a warning about an unused variable. Write `(void)y;` for that.

## Turn it on or off

In C, `-Wall` turns it on, or `-Wself-assign` alone. `-Wno-self-assign` turns it off. In C++, `v++` doesn't give it yet.
