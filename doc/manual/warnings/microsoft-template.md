# Name from a base class that depends on a template: `-Wmicrosoft-template`

A class template uses a member of its base class, and the base class depends on the template's parameter. Microsoft's compiler finds the name, and standard C++ doesn't look there.

```cpp
template <class T> struct Base { void clear(); };

template <class T> struct List : Base<T> {
  void reset() { clear(); }
};

template struct List<int>;
```

```console
$ v++ -fms-compatibility -c list.cpp
list.cpp:4:18: warning: use of member 'clear' found via unqualified lookup into dependent bases of class templates is a Microsoft extension [-Wmicrosoft-template]
    1 | template <class T> struct Base { void clear(); };
      |                                       - must qualify identifier to find this declaration in dependent base class
  ...
    4 |   void reset() { clear(); }
      |                  ^
list.cpp:1:39: note: must qualify identifier to find this declaration in dependent base class
1 warning generated.
```

When the compiler reads `reset`, it can't know what's in `Base<T>`, since each `T` can have its own. Say that it's a member:

```cpp
template <class T> struct Base { void clear(); };

template <class T> struct List : Base<T> {
  void reset() { this->clear(); }
};

template struct List<int>;
```

For a type, write `typename Base<T>::Name`. Without Microsoft's rules, a name that isn't found is an error.

## Turn it on or off

In C++, it's on by default. `-Wno-microsoft-template` turns it off. It's only given when you compile for Windows with Microsoft's rules, or with [`-fms-compatibility`](../options/ms-extensions.md).
