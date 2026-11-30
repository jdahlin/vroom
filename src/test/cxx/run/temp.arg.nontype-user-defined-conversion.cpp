// [temp.arg.nontype]/2, [expr.const]/10: a non-type template argument is
// a converted constant expression, whose conversion may be user-defined:
// a constexpr conversion function to the parameter's enumeration or
// integral type (V8's MaybeRepVector<MaybeRegisterRepresentation::Word32()>).
class Rep {
  public:
    enum class Enum : unsigned char { kWord32, kWord64, kTagged };
    explicit constexpr Rep(Enum v) : value_(v) {}
    static constexpr Rep Word32() { return Rep(Enum::kWord32); }
    static constexpr Rep Tagged() { return Rep(Enum::kTagged); }
    constexpr operator Enum() const { return value_; }

  private:
    Enum value_;
};

struct Size {
    constexpr operator int() const { return 3; }
};

template <Rep::Enum... reps> constexpr int count() { return sizeof...(reps); }
template <Rep::Enum r> constexpr int which() { return static_cast<int>(r); }
template <int n> constexpr int twice() { return 2 * n; }

static_assert(count<Rep::Word32(), Rep::Tagged()>() == 2);
static_assert(which<Rep::Tagged()>() == 2);
static_assert(twice<Size{}>() == 6);

int main()
{
    return which<Rep::Word32()>() + count<Rep::Tagged()>() + twice<Size{}>() - 7;
}
