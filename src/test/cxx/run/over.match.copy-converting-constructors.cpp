// std: c++11
/* [over.match.copy]/1: before C++17 a direct-initialization with one argument
   also asks whether it converts to the copy constructor's parameter.  Explicit
   conversion functions count there (1.2), explicit constructors and a second
   user-defined conversion of the argument do not (1.1). */
struct Text {
    char first;
    Text(const char *text) : first(*text) {}
};

struct Device {
    char name;
    Device() : Device("u") {}
    explicit Device(const Text &text) : name(text.first) {}
    Device(const Device &) = delete;
};

struct Implicit {
    char name;
    Implicit(const Text &text) : name(text.first) {}
    Implicit(const Implicit &) = default;
};

struct Source {
    explicit operator Implicit() const { return Implicit(Text("s")); }
};

int main()
{
    Device by_default;
    Device direct("d");
    Implicit implicit("i");
    Implicit converted((Source()));
    if (by_default.name != 'u' || direct.name != 'd')
        return 1;
    return implicit.name == 'i' && converted.name == 's' ? 0 : 2;
}
