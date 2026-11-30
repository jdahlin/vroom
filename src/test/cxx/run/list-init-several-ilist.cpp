/* [over.match.list]/1.1, [over.ics.list]/5 ([dcl.init.list]/3.7's example): of
   several initializer-list constructors the one whose element conversions are
   better is called */
namespace std {
template <class E> class initializer_list {
    const E *first;
    unsigned long count;

public:
    initializer_list(const E *f, unsigned long n) : first(f), count(n) {}
    initializer_list() : first(0), count(0) {}
    unsigned long size() const { return count; }
    const E *begin() const { return first; }
};
} // namespace std

struct S {
    int which;
    S(std::initializer_list<double>) : which(1) {}
    S(std::initializer_list<int>) : which(2) {}
    S() : which(3) {}
};

int main()
{
    S s1 = {1.0, 2.0, 3.0};
    S s2 = {1, 2, 3};
    S s3 = {};
    if (s1.which != 1)
        return 1;
    if (s2.which != 2)
        return 2;
    if (s3.which != 3)
        return 3;
    return 0;
}
