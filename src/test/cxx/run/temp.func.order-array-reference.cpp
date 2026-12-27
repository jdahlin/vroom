/* [temp.func.order]/6: T (&)[N] is more specialized than T &, through two
   parameters that deduce the same T[N]. */
template <class T> int chosen(T &, T &)
{
    return 1;
}
template <class T, int N> int chosen(T (&)[N], T (&)[N])
{
    return N;
}
int main()
{
    int x[2] = {1, 2}, y[2] = {3, 4};
    return !(chosen(x, y) == 2 && chosen(x[0], y[0]) == 1);
}
