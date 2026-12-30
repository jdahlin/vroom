# Member declared twice: `-Wredeclared-class-member`

You've declared the same nested class twice in one class.

```cpp
class Tree {
  struct Node;
  struct Node;
  Node *root;
};
```

```console
$ v++ -c tree.cpp
tree.cpp:3:10: warning: class member cannot be redeclared [-Wredeclared-class-member]
    2 |   struct Node;
      |          - previous declaration is here
    3 |   struct Node;
      |          ^
tree.cpp:2:10: note: previous declaration is here
1 warning generated.
```

One is enough:

```cpp
class Tree {
  struct Node;
  Node *root;
};
```

## Turn it on or off

In C++, it's on by default. `-Wno-redeclared-class-member` turns it off.
