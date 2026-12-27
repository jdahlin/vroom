/* [namespace.udecl]/14: two using-declarations of one name, the first of a
   dependent base, the second of a class known already (Boost.Cobalt's
   promises) */
struct Known {
    int await(int x)
    {
        return x + 1;
    }
    template <class T> int pick(T *)
    {
        return 5;
    }
};
template <class T> struct Dependent {
    int await(const char *)
    {
        return 100;
    }
    int pick(int)
    {
        return 6;
    }
};
template <class T> struct Both : Dependent<T>, Known {
    using Dependent<T>::await;
    using Known::await;
    using Dependent<T>::pick;
    using Known::pick;
    int sum()
    {
        T t = 0;
        return await(1) + await("a") + this->pick(t) + this->pick(&t);
    }
};
int main()
{
    Both<int> b;
    return b.sum() != 113;
}
