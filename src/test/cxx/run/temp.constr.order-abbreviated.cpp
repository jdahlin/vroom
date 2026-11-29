/* [temp.over.link]/6: abbreviated templates that differ in their
   type-constraints are different templates; [temp.constr.order]: subsumption
   is of the atomic constraints, concepts expanded */
template <class T> concept Small = sizeof(T) <= 4;
template <class T> concept Int = __is_same(T, int);
template <class T> concept SmallInt = Small<T> && Int<T>;
int h(Small auto) { return 5; }
int h(auto) { return 6; }
template <class T> int f(T) { return 0; }
template <Small T> int f(T) { return 1; }
template <SmallInt T> int f(T) { return 2; }
int main()
{
    if (h(1) != 5 || h(1.0) != 6)
        return 1;
    if (f(1) != 2 || f('a') != 1 || f(1.0) != 0)
        return 2;
    return 0;
}
