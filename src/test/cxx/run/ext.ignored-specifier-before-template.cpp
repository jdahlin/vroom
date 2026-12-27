/* [impl.clang]: inline or static before template is ignored, with a warning
   (Boost.uBLAS's BOOST_UBLAS_INLINE template<...>) */
inline template <class T> T twice(T x)
{
    return x * 2;
}
static template <class T> T thrice(T x)
{
    return x * 3;
}
inline template <> int twice(int x)
{
    return x * 20;
}
inline template long twice(long);
static template long thrice(long);

int main()
{
    if (twice(3) != 60 || twice(3L) != 6 || thrice(3) != 9)
        return 1;
    return 0;
}
