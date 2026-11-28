/* A header that uses clang's preserve_most where __has_attribute says the
 * compiler has it (V8's V8_PRESERVE_MOST).  vcc has no such convention and
 * says so: an attribute it refused held the class, then every global
 * operator new beside an overload naming the class, then a requires
 * { ::new T; } in a deduced return type's body, reported as
 * [dcl.spec.auto]/11. */
#if __has_attribute(preserve_most)
#define PRESERVE_MOST __attribute__((preserve_most))
#else
#define PRESERVE_MOST
#endif

extern "C" int printf(const char *, ...);

struct Zone {
    PRESERVE_MOST int grow(int n) { return n + 1; }
};

void *operator new(__SIZE_TYPE__, Zone *) = delete;

template <class T>
concept newable = requires { ::new T; };

struct yes {
    static constexpr int value = 1;
};
struct no {
    static constexpr int value = 2;
};

template <class T> struct iterator {
    static constexpr auto concept_tag()
    {
        if constexpr (newable<T>)
            return yes{};
        else
            return no{};
    }
    using tag = decltype(concept_tag());
};

int main()
{
    Zone z;
    printf("%d %d %d\n", z.grow(1), iterator<int>::tag::value,
           iterator<int &>::tag::value);
    return 0;
}
