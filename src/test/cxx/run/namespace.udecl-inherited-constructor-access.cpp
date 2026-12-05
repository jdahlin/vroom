// [namespace.udecl]/19: an inherited constructor is accessible where the
// base's constructor would be, whatever the using-declaration's access
// (clang's EnumType: `using TagType::TagType;` private, TagType's
// constructor protected, ASTContext a friend of TagType).
class Tag {
    friend class Context;

protected:
    int v;
    Tag(int x) : v(x) {}

public:
    int value() const { return v; }
};
class Enum final : public Tag {
    using Tag::Tag;
};
class Context {
public:
    int make() { Enum e(42); return e.value(); }
};
int main() { return Context().make() == 42 ? 0 : 1; }
