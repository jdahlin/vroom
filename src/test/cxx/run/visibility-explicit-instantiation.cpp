/* cxx-run-flags: -fvisibility=hidden -fvisibility-inlines-hidden */
/* [temp.explicit], [impl.clang]: what an explicit instantiation or
   specialization exports under -fvisibility=hidden (libc++'s
   _LIBCPP_EXTERN_TEMPLATE_TYPE_VIS and _LIBCPP_EXPORTED_FROM_ABI): a
   visibility attribute after the class-key decides the members, virtual
   table and type information of the specialization (and keeps its inline
   members from -fvisibility-inlines-hidden); one on the instantiation or
   specialization of a member decides that member, also at its definition;
   an explicit specialization of a class takes its attribute over the
   template arguments' types'; a namespace's type_visibility("default") is
   its types'; thunks and construction virtual tables follow their class */
struct __attribute__((visibility("default"))) Root {
    virtual ~Root() {}
    virtual int base() const { return 0; }
};
struct Hidden {};

template <class C> class Plain : public Root {
public:
    virtual int g() const;
    virtual int h() const { return 2; }
    int k() const;
    static int n;
};
template <class C> int Plain<C>::g() const { return 1; }
template <class C> int Plain<C>::k() const { return 3; }
template <class C> int Plain<C>::n = 4;
extern template class __attribute__((__visibility__("default"))) Plain<char>;
template class Plain<char>;
template class Plain<short>;

template <class C> struct Member {
    int f() const;
    int g() const { return 1; }
    static int n;
};
template <class C> int Member<C>::f() const { return 5; }
template <class C> int Member<C>::n = 6;
extern template __attribute__((visibility("default"))) int Member<char>::f() const;
extern template __attribute__((visibility("default"))) int Member<char>::n;
template int Member<char>::f() const;
template int Member<char>::n;

template <class C> struct Special {
    int f() const;
};
template <> __attribute__((visibility("default"))) int Special<char>::f() const;
template <> int Special<char>::f() const { return 7; }

template <class A, class B> class Whole {
public:
    virtual int d(A &) const;
    virtual ~Whole();
};
template <>
class __attribute__((visibility("default"))) Whole<char, Hidden> {
public:
    virtual int d(Hidden &) const;
    int e() const { return 8; }
    virtual ~Whole();
};
int Whole<char, Hidden>::d(Hidden &) const { return 9; }
Whole<char, Hidden>::~Whole() {}

namespace __attribute__((__type_visibility__("default"))) typed {
template <class T> struct Wrapper : Root {
    T value;
    virtual int base() const;
};
template <class T> int Wrapper<T>::base() const { return 1; }
template struct Wrapper<Hidden>;
} // namespace typed

struct VirtualBase {
    virtual ~VirtualBase() {}
    int v = 1;
};
struct __attribute__((visibility("default"))) Left : virtual VirtualBase {
    virtual int l() const { return 1; }
};
struct __attribute__((visibility("default"))) Right : virtual VirtualBase {
    virtual int r() const { return 2; }
};
struct __attribute__((visibility("default"))) Both : Left, Right {
    virtual ~Both() {}
};

int main()
{
    Plain<char> p;
    Plain<short> q;
    Both b;
    Whole<char, Hidden> w;
    typed::Wrapper<Hidden> t;
    Hidden h;
    return p.g() + p.h() + p.k() + Plain<char>::n + q.g() + Member<char>().f() +
           Member<char>::n + Special<char>().f() + w.e() + w.d(h) +
           t.base() + b.l() + b.r() - 71;
}
