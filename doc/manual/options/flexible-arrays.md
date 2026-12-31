# Arrays at the end of a structure: `-fstrict-flex-arrays`

Old C code often ends a structure with a small array and then allocates more room for it:

```c
struct Packet {
  int size;
  char data[1];
};
```

Because of that, the compiler treats any array at the end as if it could be longer than it says, and checks such as `_FORTIFY_SOURCE` skip it. `-fstrict-flex-arrays` says how much of that habit your code has, so that the remaining arrays get checked.

| Level | Last arrays that may be longer |
| --- | --- |
| 0 | all of them, which is the default |
| 1 | `[]`, `[0]`, and `[1]` |
| 2 | `[]` and `[0]` |
| 3 | only `[]`, as the C standard says |

New code should use `char data[];` and level 3. The option works in C. In C++, `v++` accepts it but always uses level 0.
