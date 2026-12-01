// [temp.deduct.call]: pack element deduction against a non-template class
// argument must not crash in specialized_template().

template <typename T> struct Box {};
struct Plain {};

template <typename... Ts> int f(Box<Ts>...) { return 1; }
int f(Plain) { return 0; }

int main()
{
    Plain p;
    return f(p);
}
