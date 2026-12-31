# Value missing in a switch: `-Wswitch`

Your `switch` handles some values of an enumeration but not all, and it has no `default`.

```c
enum Light { RED, YELLOW, GREEN };

int may_go(enum Light light) {
  switch (light) {
  case RED: return 0;
  case GREEN: return 1;
  }
  return 0;
}
```

```console
$ v++ -x c -c light.c
light.c:4:11: warning: enumeration value 'YELLOW' not handled in switch [-Wswitch]
    4 |   switch (light) {
      |           ^
1 warning generated.
```

This is most useful later on. When you add a value to the enumeration, the compiler shows you each `switch` that needs to know about it. Handle the value:

```c
enum Light { RED, YELLOW, GREEN };

int may_go(enum Light light) {
  switch (light) {
  case RED:
  case YELLOW: return 0;
  case GREEN: return 1;
  }
  return 0;
}
```

A `default` also silences the warning, but then you lose that help. Use one only if new values really can be treated like the others.

## Turn it on or off

In C, it's on by default. `-Wno-switch` turns it off. In C++, `v++` doesn't give it yet.
