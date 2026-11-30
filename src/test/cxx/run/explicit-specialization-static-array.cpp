/* [temp.expl.spec]/1.5, [temp.static]/2: an explicit specialization of a
   static data member whose declarator is an array's (its bound its own,
   not the template's definition's) or behind a ptr-operator */
template <class T> struct A {
    static int i[];
    static const char *p;
    static const char k[];
};
template <class T> int A<T>::i[4] = {9, 9, 9, 9};
template <class T> const char *A<T>::p = "template";
template <class T> const char A<T>::k[] = "foo";
template <> int A<int>::i[] = {1};
template <> const char A<int>::k[] = "foox";
template <> const char *A<int>::p = "int";
int main()
{
    if (sizeof(A<int>::i) != sizeof(int) || A<int>::i[0] != 1)
        return 1;
    if (A<char>::i[3] != 9)
        return 2;
    if (A<int>::p[0] != 'i' || A<char>::p[0] != 't')
        return 3;
    if (sizeof(A<int>::k) != 5 || A<int>::k[3] != 'x' || A<char>::k[2] != 'o')
        return 4;
    return 0;
}
