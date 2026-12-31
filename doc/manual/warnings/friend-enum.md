# Enumeration as a friend: `-Wfriend-enum`

You've declared an enumeration as a friend with the word `enum`.

```cpp
enum class State { open, closed };

class Door {
  friend enum State;
};
```

```console
$ v++ -c door.cpp
door.cpp:4:10: warning: elaborated enum specifier cannot be declared as a friend [-Wfriend-enum]
    4 |   friend enum State;
      |          ^ remove 'enum' to befriend an enum
door.cpp:4:10: note: remove 'enum' to befriend an enum
1 warning generated.
```

An enumeration has no functions, so there's nothing that could use the friendship. Remove the line, or name the class or function that you meant:

```cpp
enum class State { open, closed };

class Door {
  friend class Lock;
};
```

## Turn it on or off

In C++, it's on by default. `-Wno-friend-enum` turns it off.
