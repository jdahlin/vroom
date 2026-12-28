// [module.interface]/5, [namespace.udecl]: names exported by using-declarations
import names;
int uses(Plain p);
template <Small T> int small(T) { return 1; }
template <class T> int small(T) { return 2; }
int main() {
    Letter a{'a'};
    Number b{2};
    Plain c{3};
    Box<long> d{4};
    Loose e = loose_one;
    if (a.get() != 'a' || b.get() != 2 || d.get() != 4) return 1;
    if (e != 1 || static_cast<int>(Strict::one) != 1) return 2;
    if (seven() + three + same(5) != 15) return 3;
    if (width(1) != 1 || width(1L) != 2) return 4;
    if (small(1) != 1 || small(1LL) != 2) return 5;
    X::Plain x{6};
    if (x + c != 9 || X::seven() != 7) return 6;
    if (uses(c) != 111) return 7;
    if (now(1) != 13 || at_once != 7 || Sixes{}.six != 6) return 8;
    PlainAlias held{N::kept_there};
    PlainClass &same_class = held;
    PlainEnumeration none{};
    if (plain_variable + plain_function() + same_class.held + none != 12) return 9;
    defined::Outside o;
    if (o.one() + o.two + defined::Outside::Three{}.value + o.four(0) != 10) return 10;
    return 0;
}
