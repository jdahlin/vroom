// [over.built]/19, [over.match.oper]/3.3: <=> on a class that converts to
// a scoped enumeration has the built-in candidate of that enumeration
// beside any operator<=> declared for the class.  V8's
// MemoryRepresentation (constexpr operator Enum() and a free operator<=>),
// compared inside std::tuple's operator<=> in turboshaft's LoadOp.
// std: c++20
namespace std {
struct strong_ordering {
    signed char v;
    static const strong_ordering less, equal, equivalent, greater;
};
inline constexpr strong_ordering strong_ordering::less{-1},
    strong_ordering::equal{0}, strong_ordering::equivalent{0},
    strong_ordering::greater{1};
}

class Rep {
  public:
    enum class Enum : unsigned char { kWord32, kWord64, kTagged };
    constexpr Rep(Enum v) : value_(v) {}
    constexpr Enum value() const { return value_; }
    constexpr operator Enum() const { return value_; }

  private:
    Enum value_;
};

/* chosen over the built-in candidate, whose operands need a conversion */
constexpr std::strong_ordering operator<=>(Rep a, Rep b)
{
    return b.value() <=> a.value();
}

/* only the conversion: the built-in candidate of Enum */
class Plain {
  public:
    enum class Enum : unsigned char { a, b };
    constexpr Plain(Enum v) : value_(v) {}
    constexpr operator Enum() const { return value_; }

  private:
    Enum value_;
};

static_assert((Rep(Rep::Enum::kWord32) <=> Rep(Rep::Enum::kTagged)).v == 1);
static_assert((Plain(Plain::Enum::a) <=> Plain(Plain::Enum::b)).v == -1);

int main()
{
    Rep x(Rep::Enum::kWord64), y(Rep::Enum::kTagged);
    Plain p(Plain::Enum::b), q(Plain::Enum::a);
    return !((x <=> y).v == 1 && (p <=> q).v == 1 && (x <=> x).v == 0);
}
