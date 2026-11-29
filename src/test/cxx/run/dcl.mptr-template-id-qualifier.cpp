/* [dcl.mptr]: the nested-name-specifier of a ptr-operator may have
   simple-template-ids (abseil's Mutex::Condition), also with
   [ext:clang_nullability] after the '*'. */
template <class T> struct identity {
    using type = T;
};
struct counter {
    int value;
    int get()
    {
        return value;
    }
};
template <class T>
int call(T *object, int (identity<T>::type::*_Nonnull method)())
{
    return (object->*method)();
}
template <class T> int read(T &object, int identity<T>::type::*member)
{
    return object.*member;
}
/* a member of a template parameter as the class */
struct outer {
    using type = counter;
};
template <class T> int through(T *, int T::type::*member, counter &c)
{
    return c.*member;
}
int main()
{
    counter c{21};
    return call(&c, &counter::get) + read(c, &counter::value) +
           through(static_cast<outer *>(nullptr), &counter::value, c) - 63;
}
