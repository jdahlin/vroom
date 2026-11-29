/* [temp.explicit]/10: an extern template of a member that was explicitly
   specialized does not suppress the specialization's definition */
template <class T> struct S {
    S(const int &);
    int f() const;
    int v;
};
template <> S<char>::S(const int &);
template <> int S<char>::f() const;
extern template S<char>::S(const int &);
extern template int S<char>::f() const;
template <> S<char>::S(const int &x) : v(x) {}
template <> int S<char>::f() const { return v + 1; }

int main()
{
    S<char> s(41);
    return s.f() == 42 ? 0 : 1;
}
