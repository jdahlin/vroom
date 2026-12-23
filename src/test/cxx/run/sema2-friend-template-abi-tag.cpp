/* cxx-run-flags: -std=c++20 -fsema2 -w */
/* cxx-run-requires: os!=windows */
/* [abi:mangle.abi-tag]: a friend function template's abi_tag is its
   declaration's, which a later one repeats */
typedef __SIZE_TYPE__ size_t;
class Error {
    int code;
    template <class T>
    friend __attribute__((__abi_tag__("v1"))) Error make(T &) noexcept;

public:
    int get() const
    {
        return code;
    }
};
template <class T> __attribute__((__abi_tag__("v1"))) Error make(T &value) noexcept
{
    Error e;
    e.code = value;
    return e;
}
int main()
{
    int v = 3;
    return make(v).get() != 3;
}
