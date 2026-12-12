/* [temp.expl.spec]/7: a member function's explicit specialization
   declared (defined elsewhere) before the class template's member
   definition is never instantiated from that definition, which is not
   valid for it, also by an explicit instantiation of the class; the
   other specializations use the definition. */
template <class T> class foo {
public:
    int compare(T x, T y);
};
template <> int foo<char>::compare(char x, char y);
template <class T> int foo<T>::compare(T x, T y)
{
    void *ptr = x;
    return ptr == y;
}
template class foo<char>;
int main()
{
    int *p = 0;
    foo<int *> g;
    if (g.compare(p, p) != 1)
        return 1;
    return 0;
}
