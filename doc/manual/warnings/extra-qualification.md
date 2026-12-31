# Namespace name repeated inside the namespace: `-Wextra-qualification`

You're inside a namespace, and you've written its name again before one of its members.

```cpp
namespace net {
void open();
void net::open() {}
}
```

```console
$ v++ -c net.cpp
net.cpp:3:11: warning: extra qualification on member 'open' [-Wextra-qualification]
    3 | void net::open() {}
      |           ^
1 warning generated.
```

The name in front is for definitions outside the namespace. Here it adds nothing, and some compilers refuse it. Remove it:

```cpp
namespace net {
void open();
void open() {}
}
```

Inside a class, as in `struct List { int List::size(); };`, the same mistake is an error, and no option turns it off. Only Microsoft's rules allow it.

## Turn it on or off

In C++, it's on by default. `-Wno-extra-qualification` turns it off.
