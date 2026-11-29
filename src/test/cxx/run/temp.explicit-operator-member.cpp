// [temp.explicit]/10: an explicit instantiation of an operator member
// function makes the definition waiting outside its class (libc++'s
// basic_string<char>::operator=).
template <class C> struct bs {
    using value_type = C;
    bs& operator=(value_type c);
    bs& assign(value_type c);
    bool operator==(const bs& o) const;
    int n;
};
template <class C> bs<C>& bs<C>::operator=(value_type c)
{
    n = c;
    return *this;
}
template <class C> bs<C>& bs<C>::assign(value_type c)
{
    n = c + 1;
    return *this;
}
template <class C> bool bs<C>::operator==(const bs& o) const
{
    return n == o.n;
}
template bs<char>& bs<char>::assign(value_type);
template bs<char>& bs<char>::operator=(value_type);
template bool bs<char>::operator==(const bs&) const;
int main()
{
    bs<char> a, b;
    a = 3;
    b.assign(2);
    return (a == b) ? 1 : 0;
}
