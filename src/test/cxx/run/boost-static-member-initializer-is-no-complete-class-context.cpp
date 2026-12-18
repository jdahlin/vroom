/* [class.mem]/7: the complete-class contexts are function bodies, default
   arguments, noexcept-specifiers and default member initializers: a static
   data member's initializer is none, so a member declared after it (the
   typedef tag) does not hide the namespace tag there (boost spirit's
   make_primitive<tag::char_code<...>>). */
namespace tag {
struct lower {};
template <class T> struct base {};
template <class T> struct code {};
} // namespace tag
template <class T>
struct make {
    static const unsigned long value = sizeof(tag::base<tag::lower>);
    typedef tag::code<T> tag;
};
int main() { return make<int>::value == 1 ? 0 : 1; }
