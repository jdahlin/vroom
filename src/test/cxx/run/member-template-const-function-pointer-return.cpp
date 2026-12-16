/* [dcl.fct]/6, [temp.mem]: a const member function template whose return
   type names a function-pointer type-id in a template argument is a member
   function's, in its specializations too (libstdc++'s
   default_delete<T[]>::operator(), so every unique_ptr<T[]>). */
template <class T> struct is_conv { static const bool value = true; };
template <bool, class T = void> struct en { typedef T type; };
struct S {
    template <class U>
    typename en<is_conv<U (*)()>::value, int>::type f(U *p) const
    {
        return *p;
    }
};
int main()
{
    int x = 3;
    return S().f(&x) == 3 ? 0 : 1;
}
