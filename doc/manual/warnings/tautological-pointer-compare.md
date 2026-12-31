# Test of an address that's never null: `-Wtautological-pointer-compare`

You check whether a variable or an array has an address. It always has one.

```c
struct User { char name[20]; };

int has_name(struct User *user) { return user->name != 0; }
```

```console
$ v++ -x c -c name.c
name.c:3:48: warning: comparison of array 'user->name' not equal to a null pointer is always true [-Wtautological-pointer-compare]
    3 | int has_name(struct User *user) { return user->name != 0; }
      |                                          ~~~~~~^~~~    ~
      = help: array 'user->name' is never null
1 warning generated.
```

`name` is an array inside the structure, so this doesn't tell you whether it's empty. Look at the first character:

```c
struct User { char name[20]; };

int has_name(struct User *user) { return user->name[0] != 0; }
```

The same happens with `&count == 0`, where you probably meant `count`.

## Turn it on or off

In C, it's on by default. `-Wno-tautological-pointer-compare` turns it off. In C++, `v++` doesn't give it yet.
