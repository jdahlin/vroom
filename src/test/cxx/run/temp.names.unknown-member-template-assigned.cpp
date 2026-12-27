/* [temp.res.general]/4: N<T>::template f<0>(v) = s; is an assignment where the
   primary template declares no f: no type without typename.  Boost.QVM's
   write_vec_element */
template <class T> struct Traits {
    typedef void scalar;
};
template <int I, class V, class S> void write(V &v, S s)
{
    Traits<V>::template element<I>(v) = s;
}
template <int I, class V> void touch(V &v) { Traits<V>::template element<I>(v); }
struct Vector {
    int at[3];
};
int touched = 0;
template <> struct Traits<Vector> {
    template <int I> static int &element(Vector &v)
    {
        touched++;
        return v.at[I];
    }
};

int main()
{
    Vector v{};
    write<1>(v, 5);
    touch<2>(v);
    return v.at[1] - 5 + touched - 2;
}
