/* [temp.explicit]/10: an explicit instantiation definition of a class
   instantiates its member classes and their members, used or not: the
   static data members of Nested are defined and initialized */
int registered;
int enter(int v)
{
    registered++;
    return v;
}
template <class T> struct Outer {
    struct Nested {
        static inline int value = enter(1);
        static int defined_outside;
        struct Deeper {
            static inline T value = T(enter(2));
        };
        template <class U> struct NotInstantiated {
            static inline U value = enter(3);
        };
        void function() {}
    };
    static inline int value = enter(4);
};
template <class T> int Outer<T>::Nested::defined_outside = enter(5);
template struct Outer<char>;

int main()
{
    return registered == 4 ? 0 : 1;
}
