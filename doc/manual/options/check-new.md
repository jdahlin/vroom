# Allocator that can return null: `-fcheck-new`

`new` runs the constructor on the memory that `operator new` returns. An ordinary `operator new` never returns null, since it throws an exception when there's no memory left. `v++` therefore doesn't check.

Your own `operator new` may work in another way:

```cpp
struct Node {
  Node();
  void *operator new(unsigned long size);
  int value;
};

Node *make() { return new Node; }
```

If it returns null, `Node()` runs with `this` set to null and the program crashes. With `-fcheck-new`, `new` checks for null first, and `make` returns null.

The better way is to say it in the code. If `operator new` is `noexcept`, `v++` always checks:

```cpp
struct Node {
  Node();
  void *operator new(unsigned long size) noexcept;
  int value;
};

Node *make() { return new Node; }
```

The option is for code that you can't change. It's common in kernels and other programs that don't use exceptions.
