/* An explicit instantiation of a class leaves its excluded members implicit:
   their definitions, which would not compile for int, are not instantiated. */
#define EXCLUDED __attribute__((exclude_from_explicit_instantiation))

template <class T> struct Foo {
    EXCLUDED void member();
    EXCLUDED static void static_member();
    EXCLUDED static int data;
    int kept() { return 0; }
};

template <class T> void Foo<T>::member()
{
    using Fail = typename T::fail;
}

template <class T> void Foo<T>::static_member()
{
    using Fail = typename T::fail;
}

template <class T> int Foo<T>::data = T::fail;

template struct Foo<int>;

int main()
{
    return Foo<int>().kept();
}
