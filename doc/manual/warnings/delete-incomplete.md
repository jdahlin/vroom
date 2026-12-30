# Deleting an object of unknown type: `-Wdelete-incomplete`

You delete an object, but the compiler doesn't know its type at that place.

```cpp
class Window;

void close(Window *w) { delete w; }
```

```console
$ v++ -c window.cpp
window.cpp:3:25: warning: deleting pointer to incomplete type 'Window' may cause undefined behavior [-Wdelete-incomplete]
    1 | class Window;
      |       - forward declaration of 'Window'
    2 | 
    3 | void close(Window *w) { delete w; }
      |                         ^
window.cpp:1:7: note: forward declaration of 'Window'
1 warning generated.
```

The compiler has seen the name `Window` and not the class, so it can't call the destructor. The memory is freed, but whatever the object held is never released. Include the header that defines the class:

```cpp
class Window {
public:
  ~Window();
};

void close(Window *w) { delete w; }
```

`delete` on a `void *` has the same problem, and the same warning. Cast the pointer back to its real type first.

This often shows up in a class with a hidden implementation. Define the destructor in the source file, where the implementation is known.

## Turn it on or off

In C++, it's on by default. `-Wno-delete-incomplete` turns it off.
