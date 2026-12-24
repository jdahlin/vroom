// [temp.explicit]/10: an explicit instantiation definition of a class is one of each of its members, so the constructors,
// destructor and static data members of its member classes are defined, whether this unit uses them or not (Skia's
// SkExecutors<T>::Enabler).  The recorded symbols are the test: nothing below calls most of them.

template <typename T> struct Outer {
    struct Separate {
        explicit Separate(int v);
        ~Separate();
        int value;
        struct Deeper {
            Deeper();
            T value;
        };
    };
    struct Inside {
        Inside() : value(1) {}
        ~Inside() { value = 0; }
        static int count;
        int value;
    };
    struct OnlyDeclared;
    template <typename U> struct MemberTemplate {
        MemberTemplate() {}
    };
};
template <typename T> Outer<T>::Separate::Separate(int v) : value(v) {}
template <typename T> Outer<T>::Separate::~Separate() { value = 0; }
template <typename T> Outer<T>::Separate::Deeper::Deeper() : value(5) {}
template <typename T> int Outer<T>::Inside::count = 3;

template struct Outer<int>;

// a member class specialized before is left alone
template <typename T> struct Special {
    struct Inner {
        Inner() { T::none(); }
    };
};
template <> struct Special<int>::Inner {
    int value = 4;
};
template struct Special<int>;

// members whose constraints are not satisfied are left out, valid body or not
template <typename T> struct Constrained {
    struct Inner {
        void never()
            requires(sizeof(T) > 100)
        {
            T::none();
        }
        void not_emitted()
            requires(sizeof(T) > 100)
        {}
        void plain() {}
    };
};
template struct Constrained<int>;
template struct Constrained<char>::Inner;

// an explicit instantiation declaration defines nothing here ([temp.explicit]/11: the members are defined elsewhere)
template <typename T> struct Elsewhere {
    struct Inner {
        Inner() {}
    };
};
extern template struct Elsewhere<int>;

int main() {
    Outer<int>::Separate one(1);
    Special<int>::Inner special;
    if (one.value != 1 || special.value != 4 || Outer<int>::Inside::count != 3)
        return 1;
    return 0;
}
