// [temp.arg.template]/1: a template-id or keyword is no template template
// argument, so a function template with a template template parameter
// is not viable for get<void> or get<Trait<void>> (LLVM's TypeID::get,
// declared for both kinds of parameter).
template <typename T> struct Trait {};
struct TypeID {
    template <typename T> static int get() { return 1; }
    template <template <typename> class Tr> static int get() { return 2; }
};
int main()
{
    int a = TypeID::get<void>();
    int b = TypeID::get<Trait<void>>();
    return a == 1 && b == 1 ? 0 : 1;
}
