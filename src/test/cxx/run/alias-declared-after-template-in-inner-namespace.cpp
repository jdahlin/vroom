// [basic.scope.pdecl]: a template's definition names the alias of the outer
// namespace; the alias an inner namespace declares later is not there yet.
namespace a {
using Address = unsigned long;
namespace b {
struct P {
    template <class T> unsigned long push(T v)
    {
        Address x = reinterpret_cast<Address>(&v);
        return x != 0;
    }
};
} // namespace b
} // namespace a
namespace a::b {
using Address = char;
}
int main() { a::b::P p; return p.push(1) == 1 ? 0 : 1; }
