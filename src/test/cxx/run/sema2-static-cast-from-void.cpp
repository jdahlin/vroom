/* [expr.static.cast]/4, /6: an expression of type void is converted to void
   alone, a cast to another type no valid expression.  Boost.Hana's `to` */
void nothing() {}

template <class T> auto casts(int) -> decltype(static_cast<T>(nothing()), 1)
{
    return 1;
}
template <class T> int casts(long) { return 2; }

int main()
{
    if (casts<int>(0) != 2 || casts<int *>(0) != 2)
        return 1;
    if (casts<void>(0) != 1)
        return 2;
    return 0;
}
