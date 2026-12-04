/* [meta.rel]: is_convertible of an lvalue to a class whose copy constructor
   is defaulted beside a user-provided move constructor (LLVM's SmallSet
   test Value: insertImpl asserts is_convertible_v<Value &, Value>). */
struct Value {
    int Key;
    bool Moved;
    Value(int K) : Key(K), Moved(false) {}
    Value(const Value &) = default;
    Value(Value &&Other) : Key(Other.Key), Moved(false) { Other.Moved = true; }
};

static_assert(__is_convertible(Value &, Value), "lvalue");
static_assert(__is_convertible(const Value &, Value), "const lvalue");
static_assert(__is_convertible(Value, Value), "rvalue");
static_assert(__is_convertible(Value &&, Value), "xvalue");

int main()
{
    Value a(1);
    Value b = a;
    if (a.Moved || b.Key != 1)
        return 1;
    Value c = static_cast<Value &&>(a);
    if (!a.Moved || c.Key != 1)
        return 2;
    return 0;
}
