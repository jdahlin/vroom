/* cxx-run-flags: -std=c++20 */
/* [class.static.data]/3: a const static data member initialized outside its class: by a constant or not */
static int calls;
static int computed()
{
    return ++calls;
}
struct Cpu {
    static const bool constant;
    static const bool asked;
    static const int number;
    static constexpr bool no() { return false; }
    static bool ask() { return computed() != 0; }
};
constexpr bool Cpu::constant = Cpu::no();
const bool Cpu::asked = Cpu::ask();
const int Cpu::number = computed();
int main()
{
    return Cpu::constant || !Cpu::asked || Cpu::number != 2;
}
