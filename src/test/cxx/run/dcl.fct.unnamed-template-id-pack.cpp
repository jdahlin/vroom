/* [dcl.fct]/22: the "..." after node<T> * or node<T>, T a template
   parameter pack, expands it; it is not C's ellipsis */
template <class T> struct node {};
template <class... T> int pointers(node<T> *...)
{
    return static_cast<int>(sizeof...(T));
}
template <class... T> int values(node<T>...)
{
    return static_cast<int>(sizeof...(T));
}

int main()
{
    node<int> a;
    node<char> b;
    node<long> c;
    if (pointers(&a, &b, &c) != 3)
        return 1;
    if (values(a, b) != 2)
        return 2;
    return 0;
}
