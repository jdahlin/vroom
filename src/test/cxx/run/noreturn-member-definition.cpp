// [dcl.attr.noreturn]/1: [[noreturn]] repeated on a member's definition
// outside its class.
extern "C" [[noreturn]] void exit(int);
struct builder {
    int code;
    [[noreturn]] void raise() const;
};
[[noreturn]] void builder::raise() const
{
    exit(code - 3);
}
int main()
{
    builder{3}.raise();
}
