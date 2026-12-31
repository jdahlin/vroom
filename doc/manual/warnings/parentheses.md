# Assignment in a condition: `-Wparentheses`

You've written `=` in a condition, where `==` is far more common.

```c
int at_end(int byte) {
  if (byte = -1)
    return 1;
  return 0;
}
```

```console
$ v++ -x c -c input.c
input.c:2:12: warning: using the result of an assignment as a condition without parentheses [-Wparentheses]
    2 |   if (byte = -1)
      |       ~~~~~^~~~
```

This stores -1 in `byte` and then tests the result. Since -1 isn't zero, the condition is always true, and the function returns 1 whatever you pass it. To compare, use two equals signs:

```c
if (byte == -1)
```

Sometimes you do want to assign and test in one go, most often in a loop that reads input. An extra pair of parentheses tells the compiler, and the reader, that it's no typo:

```c
while ((byte = next_byte())) {
  process(byte);
}
```

The message ends with two notes, one for each of these fixes. `--fix` applies neither, since only you know which one you meant.

## Turn it on or off

In C, this warning is on by default, and `-Wno-parentheses` turns it off. In C++, `v++` doesn't give it yet, not even with `-Wall`.
