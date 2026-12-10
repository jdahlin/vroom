// [class.static.data]: a member variable template partial specialization
// declared in the class without an initializer and defined outside it is
// one partial specialization
struct S {
    template <class T>
    static int v;
    template <class T>
    static int v<T *>;
};
template <class T>
int S::v = 1;
template <class T>
int S::v<T *>;

int main()
{
    S::v<int *> += 2;
    if (S::v<int *> != 2 || S::v<int> != 1)
        return 1;
    return 0;
}
