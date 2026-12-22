/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [class.compare.default]: what a defaulted comparison may not be, and the use
   of a deleted one */
struct Qualified {
    int a;
    bool operator==(const Qualified &) const volatile = default;
    bool operator!=(const Qualified &) const && = default;
};
struct Templated {
    template <class T> bool operator==(const T &) const = default;
};
struct Placeholder {
    decltype(auto) operator<=>(const Placeholder &) const = default;
};
struct Stranger {
    int a;
};
bool operator==(const Stranger &, const Stranger &) = default;

struct Refers {
    int &r;
    bool operator==(const Refers &) const = default;
};
union Either {
    int a;
    friend bool operator==(const Either &, const Either &) = default;
};
struct Variant {
    union {
        int a;
        float b;
    };
    bool operator==(const Variant &) const = default;
};
void use(Refers &r, Either &e, Variant &v)
{
    (void)(r == r);
    (void)(e == e);
    (void)(v == v);
}
