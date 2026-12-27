//% flags -fvisibility-inlines-hidden
/* [impl.clang], [ext:gnu_attributes] visibility: -fvisibility-inlines-hidden
   hides the inline functions defined here (templates' by their own
   definitions), not those of an explicitly instantiated class; an explicit
   instantiation's attribute, qualified too; a namespace's; the replaceable
   allocation functions stay visible */
void *operator new(decltype(sizeof(0)) size) { return __builtin_malloc(size); }
void operator delete(void *p) noexcept { __builtin_free(p); }
void operator delete(void *p, decltype(sizeof(0))) noexcept
{
    __builtin_free(p);
}

struct Members {
    int inside() { return 1; }
    int outside();
    template <class T> int inline_later(T);
    template <class T> int plain_later(T);
};
int Members::outside() { return 2; }
template <class T> inline int Members::inline_later(T) { return 3; }
template <class T> int Members::plain_later(T) { return 4; }

template <class T> struct Family {
    int inside() { return 5; }
    int plain_later();
    int inline_later();
};
template <class T> int Family<T>::plain_later() { return 6; }
template <class T> inline int Family<T>::inline_later() { return 7; }
template struct Family<char>;

template <class T> int plain(T) { return 8; }
template <class T> inline int declared_inline(T) { return 9; }

namespace outer
{
template <class T> class Instantiated {
public:
    int get() const { return 10; }
};
} // namespace outer
extern template class __attribute__((
    visibility("default"))) outer::Instantiated<int>;
template class outer::Instantiated<int>;

namespace hidden_names __attribute__((visibility("hidden")))
{
int function() { return 11; }
struct Class {
    virtual ~Class() {}
    virtual int number() { return 12; }
};
} // namespace hidden_names

int main()
{
    Members m;
    Family<int> f;
    outer::Instantiated<int> i;
    hidden_names::Class *c = new hidden_names::Class;
    int sum = m.inside() + m.outside() + m.inline_later(1) + m.plain_later(1) +
              f.inside() + f.plain_later() + f.inline_later() + plain(1) +
              declared_inline(1) + i.get() + hidden_names::function() +
              c->number();
    delete c;
    return sum != 78;
}
