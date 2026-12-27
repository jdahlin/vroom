/* [over.ref]/1, [class.dtor]: p->~T() of a dependent p of class type is
   (p.operator->())->~T(), not (*p).~T().  Boost.Intrusive's
   bounded_reference_cont */
int destroyed = 0;

struct Value {
    ~Value() { destroyed++; }
};
template <class T> struct Reference {
    T *at;
    operator T &() const { return *at; }
};
template <class T> struct Pointer {
    T *at;
    Reference<T> operator*() const { return {at}; }
    T *operator->() const { return at; }
};
template <class T> struct Outer {
    Pointer<T> inner;
    Pointer<T> operator->() const { return inner; }
};
template <class P, class T> void destroy(P p)
{
    typedef T val_type;
    p->~val_type();
}
union Room {
    Value value;
    Room() {}
    ~Room() {}
};

int main()
{
    Room room;
    Pointer<Value> pointer{&room.value};
    destroy<Pointer<Value>, Value>(pointer);
    destroy<Outer<Value>, Value>(Outer<Value>{pointer});
    destroy<Value *, Value>(&room.value);
    return destroyed - 3;
}
