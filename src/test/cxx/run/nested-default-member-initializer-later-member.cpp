/* [class.mem]/6: a default member initializer of a nested class is a
   complete-class context of the enclosing class too: it names a member
   declared later in the enclosing class (llvm's RegisterBankInfo::
   InstructionMapping, ID = InvalidMappingID) */
struct outer {
    struct inner {
        unsigned id = invalid;
        unsigned get() const { return id + later(); }
    };
    inner first;
    /* ... twice nested, in an anonymous union, and of a constexpr defaulted
       constructor, which is constant only with the initializer known */
    struct middle {
        struct deep {
            union {
                unsigned value = invalid;
                char bytes[4];
            };
            constexpr deep() = default;
        };
        const unsigned id = invalid + 1;
    };
    middle::deep third;
    middle fourth;
    static const unsigned invalid = 41;
    static unsigned later() { return 1; }
};
static_assert(outer::middle::deep{}.value == 41);
static_assert(sizeof(outer::middle::deep) == 4);
static_assert(!__is_trivially_constructible(outer::middle::deep));

int main()
{
    outer::inner i;
    outer o;
    if (o.third.value != 41 || o.fourth.id != 42)
        return 2;
    return i.get() + o.first.get() == 84 ? 0 : 1;
}
