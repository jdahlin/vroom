/* [abi:calls] and the psABI: classes by how they travel in a call */
struct Empty {};
struct Move_only {
    long value;
    Move_only(long v) : value(v) {}
    Move_only(const Move_only &) = delete;
    Move_only(Move_only &&) = default;
};
struct Deleted_all_but_move_nontrivial {
    long value;
    Deleted_all_but_move_nontrivial(long v) : value(v) {}
    Deleted_all_but_move_nontrivial(const Deleted_all_but_move_nontrivial &o)
        : value(o.value + 1)
    {
    }
};
struct Base_int {
    int a;
};
struct Base_float {
    float b;
};
struct Derived : Base_int, Base_float {
    float c;
};
struct With_pointer_to_member {
    int Derived::*data;
};
struct Methods {
    int get() const
    {
        return 5;
    }
};
struct alignas(16) Aligned {
    int a;
};
struct Packed {
    char a;
    int b;
} __attribute__((packed));
struct Floats {
    float a, b, c;
};
struct Mixed_union {
    union {
        Empty empty;
        float f;
    };
};
struct Tail {
    long a;
    [[no_unique_address]] Empty e;
    int b;
};
struct Int128_holder {
    __int128 v;
};
struct Long_double_holder {
    long double v;
};
struct Wrapped_bool {
    bool a;
    Empty e;
    bool b;
};

using Method = int (Methods::*)() const;

long take_move(Move_only a, Deleted_all_but_move_nontrivial b, long c);
Move_only make_move(long v);
float take_derived(Derived d, Mixed_union m, Floats f);
Derived make_derived(int a);
Floats make_floats(float a);
long take_members(Method m, int Derived::*d, With_pointer_to_member w,
                  const Derived &object, long tail);
Method make_method();
long take_odd(Aligned a, Packed p, Tail t, Wrapped_bool w, long z);
Tail make_tail(long a);
long take_wide(long a, Int128_holder b, long c, Long_double_holder d,
               long e);
Int128_holder make_int128(long v);
Long_double_holder make_long_double(long v);
