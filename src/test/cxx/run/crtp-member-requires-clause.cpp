// [temp.constr.decl]/4: a trailing requires-clause on a non-template member
// function of a CRTP base class template is not evaluated eagerly while the
// derived class template argument is still incomplete.

template <class Derived> struct Visitor {
    static constexpr bool use_size() { return false; }
    int visit(int x)
        requires(!Derived::use_size());
    int visit(int x, int sz)
        requires(Derived::use_size());
};

template <class Derived>
int Visitor<Derived>::visit(int x)
    requires(!Derived::use_size())
{
    return x + 1;
}

struct Concrete : Visitor<Concrete> {};

int main() {
    Concrete c;
    if (c.visit(41) != 42)
        return 1;
    return 0;
}
