// These names need productions the Microsoft mangler does not yet implement.
template <class T> struct Box;
void box(Box<int>);
void boxes(Box<int> *, Box<long> *);
void vec(Box<Box<int>>);

// MSVC-UNSUPPORTED: 3
