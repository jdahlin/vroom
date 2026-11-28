/* [temp.variadic]/7 in a vector's list (libc++'s __load_vector and
   __partial_load: _VecT{__iter[_Indices]...}) */
typedef int v4 __attribute__((ext_vector_type(4)));
template <unsigned long... I> struct seq {};
template <unsigned long... I> v4 load(const int *p, seq<I...>)
{
    return v4{p[I]...};
}
template <unsigned long... L, unsigned long... Z>
v4 part(const int *p, seq<L...>, seq<Z...>)
{
    return v4{p[L]..., ((void)Z, 0)...};
}
int main()
{
    int a[4] = {1, 2, 3, 4};
    v4 v = load(a, seq<0, 1, 2, 3>{});
    v4 w = part(a, seq<0, 1>{}, seq<0, 1>{});
    if (v[0] != 1 || v[3] != 4 || w[1] != 2 || w[2] != 0 || w[3] != 0)
        return 1;
    return 0;
}
