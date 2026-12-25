/* [temp.explicit]/11: what an explicit instantiation declaration names is
   the other unit's, a member class's members and an inline static data member
   too ([impl.clang]) */
#ifndef SHARED_H
#define SHARED_H

int next();
/* (UNIT: whose initializer it is) */
template <class T> struct Library {
    static inline int inline_member = next() * 0 + UNIT;
    static inline thread_local int per_thread = next() * 0 + UNIT;
    static constexpr int constant = 5;
    struct Nested {
        static inline int member = next() * 0 + UNIT;
        virtual int called() { return 7; }
        int outside();
        virtual ~Nested();
    };
    int outside();
};
template <class T> int Library<T>::outside() { return 6; }
template <class T> int Library<T>::Nested::outside() { return 8; }
template <class T> Library<T>::Nested::~Nested() {}

extern template struct Library<int>;

#endif
