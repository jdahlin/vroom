/* [temp.inst]/2: a member class of a specialization is declared, not
   defined, with it: one holding an object of a template argument still
   being defined (V8's base::ContextualClass<T>), or of the specialization
   itself (llvm-libc's BigInt::Division), is defined where it is needed */
template <class Derived, class VarType> class Variable {
public:
    class Scope {
    public:
        Scope() : previous(top) { top = this; }
        ~Scope() { top = previous; }
        VarType &value() { return held; }

    private:
        VarType held;
        Scope *previous;
    };
    static VarType &get() { return top->value(); }

private:
    inline static Scope *top = nullptr;
};
struct Self : Variable<Self, Self> {
    int n = 5;
};

template <class Word> struct Big {
    struct Division {
        Big quotient{};
        Big remainder{};
    };
    Word value{};
    Division divide(Word d) const {
        Division r;
        r.quotient.value = value / d;
        r.remainder.value = value % d;
        return r;
    }
};

int main() {
    Self::Scope scope;
    if (Self::get().n != 5)
        return 1;
    Big<unsigned> b;
    b.value = 17;
    auto r = b.divide(5);
    return r.quotient.value * 10 + r.remainder.value - 32;
}
