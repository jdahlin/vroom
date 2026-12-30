# Friend that the compiler ignores: `-Wunsupported-friend`

You've made a friend of something inside a class that the compiler doesn't know yet, because it depends on a template parameter.

```cpp
template <class T> class Store {
  template <class U> friend class T::Reader;
  int secret;
};
```

```console
$ v++ -c store.cpp
store.cpp:2:38: warning: dependent nested name specifier for friend template declaration is not supported; ignoring this friend declaration [-Wunsupported-friend]
    2 |   template <class U> friend class T::Reader;
      |                                      ^
1 warning generated.
```

`v++` can't check such a friend, and neither can clang. Depending on the form, the friend is ignored, or access control is turned off for the class. The message says which one.

Making the outer class a friend avoids the problem:

```cpp
template <class T> class Store {
  friend T;
  int secret;
};
```

## Turn it on or off

In C++, it's on by default. `-Wno-unsupported-friend` turns it off.
