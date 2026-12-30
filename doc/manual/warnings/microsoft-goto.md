# Microsoft's extensions: `-Wmicrosoft-goto`

You compile for Windows, or with `-fms-compatibility`, and the code relies on something that Microsoft's compiler allows and the standard doesn't.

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

A template can't see what's in a base class that depends on `T`. Say that it's a member:

```cpp
template <class T> struct Base { void clear(); };

template <class T> struct List : Base<T> {
  void reset() { this->clear(); }
};

template struct List<int>;
```

| Warning | Reports |
| --- | --- |
| `-Wmicrosoft-template` | a name from a base class that depends on the template |
| `-Wmicrosoft-goto` | a `goto` that skips a variable's initialization |
| `-Wmicrosoft-redeclare-static` | a function declared first without `static` and then with it; needs `-pedantic` |
| `-Winconsistent-dllimport` | a function declared again without its `__declspec(dllimport)` |

Without Microsoft's rules, the first three are errors, so fix them if the code should also compile on other systems.

## Turn it on or off

In C++, it's on by default. `-Wno-microsoft-goto` turns it off.
