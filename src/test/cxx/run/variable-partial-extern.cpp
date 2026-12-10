/* [basic.def]/2: a variable template's partial specialization declared
   extern and then defined */
extern "C" int printf(const char *, ...);

template <class U> int v = 1;
template <class U> extern int v<U *>;
template <class T> int v<T *> = 3;
template <class U> extern int v<U *>;

int main()
{
    printf("%d %d\n", v<int *>, v<int>);
    return 0;
}
