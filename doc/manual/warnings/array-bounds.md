# Index outside the array: `-Warray-bounds`

You use an index that the array doesn't have.

```c
int last_day(void) {
  int days[7] = {31, 28, 31, 30, 31, 30, 31};
  return days[7];
}
```

```console
$ v++ -x c -c week.c
week.c:3:10: warning: array index 7 is past the end of the array (that has type 'int[7]') [-Warray-bounds]
    2 |   int days[7] = {31, 28, 31, 30, 31, 30, 31};
      |   - array 'days' declared here
    3 |   return days[7];
      |          ^    ~
      +-----+-----+-----+-----+ +-----+
      | [0] | [1] | ... | [6] | | [7] |
      +-----+-----+-----+-----+ +-----+
      'days': 7 x 'int', 28 bytes
                                   ^ index 7: bytes 28..31, just past the end
week.c:2:3: note: array 'days' declared here
1 warning generated.
```

Indexes start at 0, so seven elements end at 6:

```c
int last_day(void) {
  int days[7] = {31, 28, 31, 30, 31, 30, 31};
  return days[6];
}
```

The compiler sees only constant indexes. To catch the rest while the program runs, use [`-fsanitize=array-bounds`](../options/sanitize.md), which also works in C++.

## Turn it on or off

In C, it's on by default. `-Wno-array-bounds` turns it off. In C++, `v++` doesn't give it yet.
