/* cxx-run-flags: -fsema2 */
/* [temp.explicit]/11, /12: an explicit instantiation declaration and then the
   definition, in one unit: a header's and its source file's.  The definition
   defines each member, also one whose value was used in between.  /4: one that
   names a member class emits its virtual table, wherever its functions are
   defined; a member class specialized explicitly is an ordinary one, though
   an instantiation declaration names the class around it.  (What is defined is
   in .symbols; the C++ run time's tables are defined here, by symbol.) */
extern "C" {
int printf(const char *, ...);
void *_ZTVN10__cxxabiv117__class_type_infoE[4];
}

template <class T> struct Constants {
    static const int outside = 1, unused = 2;
    static constexpr int constexpr_ = 3;
    static inline const int inline_ = 4;
    struct Nested {
        static constexpr int value = 5;
    };
};
template <class T> const int Constants<T>::outside;
template <class T> const int Constants<T>::unused;
template <class T> constexpr int variable = 6;

extern template struct Constants<int>;
extern template const int variable<int>;
int bounds[Constants<int>::outside + Constants<int>::constexpr_ +
           Constants<int>::inline_ + Constants<int>::Nested::value +
           variable<int>];
const int *addresses[] = {
    &Constants<int>::outside,       &Constants<int>::constexpr_,
    &Constants<int>::inline_,       &Constants<int>::unused,
    &Constants<int>::Nested::value, &variable<int>};
template struct Constants<int>;
template const int variable<int>;

template <class T> struct Tables {
    struct Outside {
        virtual int function();
        int other();
    };
    struct Inside {
        virtual int function() { return 2; }
    };
    struct Specialized {
        int function();
    };
};
template <class T> int Tables<T>::Outside::function() { return 1; }
template <class T> int Tables<T>::Outside::other() { return 3; }
template struct Tables<char>::Outside;
template struct Tables<char>::Inside;

template <> struct Tables<long>::Specialized {
    virtual int function() { return 8; }
};
extern template struct Tables<long>;

int call(Tables<long>::Specialized *of) { return of->function(); }

int main()
{
    int sum = 0;
    for (const int *address : addresses)
        sum += *address;
    Tables<long>::Specialized specialized;
    printf("%d %d %d\n", (int)(sizeof(bounds) / sizeof(int)), sum,
           call(&specialized));
    return 0;
}
