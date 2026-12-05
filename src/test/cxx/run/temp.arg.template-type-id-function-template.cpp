// [temp.arg.template]/1: a template-id, keyword, class or enumeration is no
// template template argument, so a function template with a template
// template parameter is not viable for get<void>, get<Trait<void>>,
// get<Attribute> or get<Kind> (LLVM's TypeID::get, declared for both kinds
// of parameter).
template <typename T> struct Trait {};
struct Attribute {};
enum Kind { K };
struct TypeID {
    template <typename T> static int get() { return 1; }
    template <template <typename> class Tr> static int get() { return 2; }
};
int main()
{
    int a = TypeID::get<void>();
    int b = TypeID::get<Trait<void>>();
    int c = TypeID::get<Attribute>();
    int d = TypeID::get<Kind>();
    return a == 1 && b == 1 && c == 1 && d == 1 ? 0 : 1;
}
