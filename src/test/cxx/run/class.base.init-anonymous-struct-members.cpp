// [class.base.init]/2, [class.union.anon]: a mem-initializer-id may name a
// member of an anonymous struct inside an anonymous union (clang's
// extension), from a template constructor and a delegating one, as V8's
// turboshaft::Type does.  A member body of a class whose definition the
// front end could not analyse is not analysed either (no mem-initializer
// error for the class not analysed).
typedef unsigned char u8;
typedef unsigned u32;
typedef unsigned long u64;

struct Type {
    enum class Kind : u8 { kInvalid, kNone, kAny };

    Type() : Type(Kind::kInvalid) {}
    Kind kind() const { return kind_; }
    bool IsAny() const { return kind_ == Kind::kAny; }
    u32 bits() const { return bitfield_; }

  protected:
    template <typename Payload>
    Type(Kind kind, u8 sub_kind, u32 bitfield, const Payload &payload)
        : kind_(kind), sub_kind_(sub_kind), bitfield_(bitfield)
    {
        payload_[0] = static_cast<u64>(sizeof(Payload));
        if constexpr (sizeof(Payload) < sizeof(payload_))
            payload_[1] = 7;
    }

    union {
        struct {
            Kind kind_;
            u8 sub_kind_;
            u32 bitfield_;
        };
        u64 header_;
    };

  private:
    u64 payload_[2];
    struct Empty {
    };

  public:
    explicit Type(Kind kind) : Type(kind, 0, 5, Empty{}) {}
    u64 payload1() const { return payload_[1]; }
};

int main()
{
    Type a;
    Type b(Type::Kind::kAny);
    if (a.kind() != Type::Kind::kInvalid || a.IsAny())
        return 1;
    if (!b.IsAny() || b.bits() != 5 || b.payload1() != 7)
        return 2;
    return 0;
}
