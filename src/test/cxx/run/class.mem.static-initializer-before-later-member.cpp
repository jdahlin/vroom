/* [class.mem.general]: the initializer of a static data member is no
   complete-class context, as a default member initializer is: a member that
   the class declares after it hides nothing in it (Boost.Spirit's
   make_primitive, whose later member typedef is named tag, as a namespace) */
extern "C" int printf(const char *, ...);

namespace tag
{
template <class T> struct base {
    static const int size = sizeof(T);
};
struct no_case {
    char bytes[3];
};
} // namespace tag

template <class M, class T> struct has {
    static const int value = T::size;
};
template <class T> struct holds {
    static const int size = 100;
};
template <int N> struct counted {
    static const int count = N;
};

template <class M> struct in_template {
    static int const no_case = has<M, tag::base<tag::no_case> >::value;
    static constexpr int braced{tag::base<tag::no_case>::size + 1};
    typedef counted<no_case> tag;
    typedef holds<tag> result;
};

struct plain {
    static const int first = has<int, tag::base<tag::no_case> >::value;
    static inline int with_lambda = [] {
        struct local {
            int size = later();
            static int later()
            {
                return tag::base<tag::no_case>::size;
            }
        };
        return local().size;
    }();
    struct nested {
        static const int inner = tag::base<tag::no_case>::size;
    };
    int complete = tag();
    typedef int tag;
};

int main()
{
    printf("%d %d %d %d\n", in_template<int>::no_case,
           in_template<int>::braced, in_template<int>::tag::count,
           in_template<int>::result::size);
    printf("%d %d %d %d\n", plain::first, plain::with_lambda,
           plain::nested::inner, plain().complete);
    return 0;
}
