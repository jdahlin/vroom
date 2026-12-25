/* cxx-run-flags: -std=c++20 -fsema2 */
/* [basic.lookup.elab]/1: a lookup for a type ignores the function that hides
   the base's enumeration */
struct Allocator {
    enum class Type { Plain, Keyed };
    virtual enum Type Type() const = 0;
};
struct Default : Allocator {
    enum Type Type() const override;
};
enum Default::Type Default::Type() const { return Type::Keyed; }

int main()
{
    Default d;
    const Allocator &a = d;
    return a.Type() != Allocator::Type::Keyed;
}
