/* [ext:gnu_attributes] exclude_from_explicit_instantiation on a member class
   of an explicitly instantiated class: neither it nor its members are
   instantiated without a use; a member class beside it is */
int registered;
int enter()
{
    return ++registered;
}
#define EXCLUDE __attribute__((exclude_from_explicit_instantiation))
template <class T> struct Outer {
    struct EXCLUDE Excluded {
        static void function()
        {
            using Fail = typename T::fail;
        }
        static inline int value = enter();
    };
    struct Included {
        EXCLUDE static void function()
        {
            using Fail = typename T::fail;
        }
        static int present()
        {
            return 1;
        }
        static inline int value = enter();
    };
};
template struct Outer<int>;

int main()
{
    return registered == 1 ? 0 : 1;
}
