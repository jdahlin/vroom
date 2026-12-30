# Constant doesn't fit in a bit-field: `-Wbitfield-constant-conversion`

A bit-field has only the bits you gave it. You've stored a constant that needs more, so the field gets another value.

```c
struct Packet {
  unsigned level : 2;
};

void raise(struct Packet *p) { p->level = 5; }
```

```console
$ v++ -x c -c level.c
level.c:5:41: warning: implicit truncation from 'int' to bit-field changes value from 5 to 1 [-Wbitfield-constant-conversion]
    5 | void raise(struct Packet *p) { p->level = 5; }
      |                                         ^ ~
1 warning generated.
```

Two bits hold 0 to 3. The 5 loses its highest bit and becomes 1. Give the field enough bits for the largest value you store:

```c
struct Packet {
  unsigned level : 3;
};

void raise(struct Packet *p) { p->level = 5; }
```

A signed field with one bit is a special case with its own name, `-Wsingle-bit-bitfield-constant-conversion`. After `int on : 1`, the field can hold 0 and -1 but not 1, so a test such as `p->on == 1` is never true. Declare flags as `unsigned` or `_Bool`.

## Turn it on or off

In C, it's on by default. `-Wno-bitfield-constant-conversion` turns it off. In C++, `v++` doesn't give it yet.
