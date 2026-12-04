/* [dcl.init.list]/3.9, [over.ics.list]/9: insert({p}) with an lvalue p of
   the parameter's type: a reference initialized from the single element
   binds it directly, which an rvalue reference cannot do for an lvalue, so
   only the const lvalue reference is viable (LLVM's
   DenseSet<Type *>::insert({ScalarTy})); a prvalue element prefers the
   rvalue reference. */
struct T {
    int v;
};

struct Set {
    int insert(T *const &) { return 1; }
    int insert(T *&&) { return 2; }
    static int number(const int &) { return 1; }
    static int number(int &&) { return 2; }
};

/* [over.ics.list]/9, [over.ics.rank]/3.2.3: {} value-initializes a
   temporary, an rvalue, for either reference: T&& is chosen (clang's
   over.ics.list/p6.cpp), for a scalar and for a class */
template <class U> struct Pick {
    static int foo(const U &) { return 1; }
    static int foo(U &&) { return 2; }
};

T *make(T *p)
{
    return p;
}

int main()
{
    Set s;
    T t = {0};
    T *p = &t;
    const int k = 4;
    if (s.insert({p}) != 1)
        return 1;
    if (s.insert({make(p)}) != 2)
        return 2;
    if (s.insert(p) != 1)
        return 3;
    if (s.insert({&t}) != 2)
        return 4;
    /* [over.ics.list]/9: an empty list and a one-element list of an int
       bind a temporary: the rvalue reference is better */
    if (Set::number({}) != 2)
        return 5;
    if (Set::number({3}) != 2)
        return 6;
    int i = 3;
    if (Set::number({i}) != 1)
        return 7;
    if (Pick<int>::foo({}) != 2)
        return 8;
    if (Pick<T>::foo({}) != 2)
        return 9;
    if (Pick<T>::foo({5}) != 2)
        return 10;
    if (Pick<T>::foo({t}) != 1)
        return 11;
    return k - 4;
}
