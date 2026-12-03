/* [namespace.udecl]/1, /19: a base's member class template named by a
   using-declaration is a member of the derived class with the
   declaration's access (LLVM's TrailingObjects: using
   ParentType::OverloadToken) */
struct TB {
protected:
    template <class T> struct OverloadToken { static int size() { return sizeof(T); } };
};
struct D : private TB {
public:
    using TB::OverloadToken;
};
template <class B> struct E : private TB {
public:
    using TB::OverloadToken;
};
int main()
{
    if (D::OverloadToken<int>::size() != 4)
        return 1;
    if (E<char>::OverloadToken<double>::size() != 8)
        return 2;
    return 0;
}
