/* [class.copy.assign]/1: a member function template named operator= is no
   copy or move assignment operator, so a defaulted one is declared beside it
   (libstdc++'s weak_ptr) */
template<typename T> struct Ptr {
    int v = 0;
    Ptr() = default;
    Ptr(const Ptr &) = default;
    template<typename U> Ptr &operator=(const Ptr<U> &r) noexcept
    {
        v = r.v + 1;
        return *this;
    }
    Ptr &operator=(const Ptr &) noexcept = default;
    Ptr &operator=(Ptr &&) noexcept = default;
};

int main()
{
    Ptr<int> a, b;
    a.v = 5;
    b = static_cast<Ptr<int> &&>(a);
    Ptr<long> c;
    c.v = 1;
    b = c;
    return b.v == 2 ? 0 : 1;
}
