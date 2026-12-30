# Reading through a `void` pointer: `-Wvoid-ptr-dereference`

You use `*` on a `void *`. That pointer doesn't say what it points to, so there's nothing to read.

```c
void touch(void *p) { (void)*p; }
```

```console
$ v++ -x c -c touch.c
touch.c:1:29: warning: ISO C does not allow indirection on operand of type 'void *' [-Wvoid-ptr-dereference]
    1 | void touch(void *p) { (void)*p; }
      |                             ^~
1 warning generated.
```

Convert the pointer to the type that's really there:

```c
void touch(void *p) { (void)*(volatile char *)p; }
```

In C++, this is an error.

## Turn it on or off

In C, it's on by default. `-Wno-void-ptr-dereference` turns it off.
