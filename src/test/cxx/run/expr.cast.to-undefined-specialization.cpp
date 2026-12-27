/* [expr.cast]/5: a pointer cast to a specialization of a class template that
   is only declared: an incomplete class is unrelated.  Boost.Python's
   allow_null */
template <class T> struct NullOk;
template <class T> NullOk<T> *allow_null(T *p) { return (NullOk<T> *)p; }
template <class T> T *manage(NullOk<T> *p) { return (T *)p; }
struct Object {
    int value;
};

int main()
{
    Object o{3};
    return manage(allow_null(&o))->value - 3;
}
