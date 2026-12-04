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
    return k - 4;
}
