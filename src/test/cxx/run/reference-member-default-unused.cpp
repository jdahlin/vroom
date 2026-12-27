/* [class.base.init]/11, [class.default.ctor]/4: a default member initializer
   that binds a reference member to a temporary is an error only when the
   defaulted constructor that uses it is defined, which no use here needs
   (WebKit's GCOwnedDataScope<const String &>) */
struct Text {
    int length;
    Text(int n = 0) : length(n) {}
    ~Text() { length = -1; }
};

template <class T> struct Scope {
    Scope() = default;
    Scope(T value) : data(value) {}
    ~Scope() {}
    T data{};
};

struct Aggregate {
    const Text &text{};
};

static const Text text(5);

static Scope<const Text &> scope()
{
    return {text};
}

int main()
{
    Scope<Text> owned;
    Aggregate a{text};
    return scope().data.length != 5 || owned.data.length || a.text.length != 5;
}
