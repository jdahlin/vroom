using u8 = unsigned char;
using u64 = unsigned long long;

namespace
{

enum class Kind : u8 { kAdd = 1, kSub = 2 };

struct Rep {
    u8 value;
    constexpr Rep(u8 v) : value(v) {}
};

struct KindField {
    using type = Kind;
    static constexpr u64 encode(Kind k)
    {
        return static_cast<u64>(k) << 8;
    }
};

struct RepField {
    using type = Rep;
    static constexpr u64 encode(Rep r)
    {
        return static_cast<u64>(r.value) << 16;
    }
};

struct TagField {
    using type = int;
    static constexpr u64 encode(int x)
    {
        return static_cast<u64>(x) << 24;
    }
};

template <u64 Value>
struct Mask {
    static constexpr u64 value = Value;
};

template <typename... Fields>
struct MaskBuilder {
    static constexpr u64 encode_all(typename Fields::type... args)
    {
        return (u64{1} | ... | Fields::encode(args));
    }

    template <typename Fields::type... Args>
    using For = Mask<encode_all(Args...)>;
};

using TwoFields = MaskBuilder<KindField, RepField>;
using ThreeFields = MaskBuilder<KindField, RepField, TagField>;
using OneField = MaskBuilder<KindField>;
using NoFields = MaskBuilder<>;

using M2 = TwoFields::For<Kind::kSub, Rep{3}>;
using M3 = ThreeFields::For<Kind::kAdd, Rep{5}, 7>;
using M1 = OneField::For<Kind::kAdd>;
using M0 = NoFields::For<>;

} // namespace

int main()
{
    if (M2::value != (u64{1} | (u64{2} << 8) | (u64{3} << 16)))
        return 1;
    if (M3::value != (u64{1} | (u64{1} << 8) | (u64{5} << 16) | (u64{7} << 24)))
        return 2;
    if (M1::value != (u64{1} | (u64{1} << 8)))
        return 3;
    if (M0::value != u64{1})
        return 4;
    return 0;
}
