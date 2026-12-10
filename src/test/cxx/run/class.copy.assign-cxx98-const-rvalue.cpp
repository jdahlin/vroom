// before C++11, a declared operator=(const X &&) takes a const rvalue
/* cxx-run-flags: -std=c++98 -Wno-c++11-extensions */
struct X {
    int operator=(const X &&) const { return 7; }
};
const X make() { return X(); }

int main()
{
    const X x = X();
    if ((x = make()) != 7)
        return 1;
    return 0;
}
