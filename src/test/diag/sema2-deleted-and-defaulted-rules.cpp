/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [dcl.fct.def.delete], [dcl.fct.def.default]: what may not be deleted or
   defaulted, and the words for the use of what is deleted */
int main() = delete;

template <class T> void any(T) = delete;
void uses(int i)
{
    any(i);
}

struct Message {
    Message(int) = delete("give two");
    void old() = delete("use fresh");
    Message operator+(int) = delete("no sum");
};
void messages(Message &m)
{
    Message made(1);
    m.old();
    m + 1;
}

struct Base {
    virtual void kept();
    virtual void gone() = delete;
};
struct Derived : Base {
    void kept() override = delete;
    void gone() override;
};

struct NotSpecial {
    NotSpecial(int) = default;
    template <class T> NotSpecial(T *) = default;
    void operator=(const NotSpecial &) = default;
};
struct DefaultArgument {
    DefaultArgument(int = 0) = default;
};
struct ByValue {
    ByValue &operator=(ByValue) = default;
};

struct Slow {
    Slow();
    Slow(const Slow &);
};
struct Fast {
    constexpr Fast() = default;
    constexpr Fast(const Fast &) = default;
    Slow member;
};

struct Reference {
    Reference();
    int &r;
};
Reference::Reference() = default;

template <class T> struct Late {
    Late();
    const T value;
};
template <class T> Late<T>::Late() = default;
Late<int> late;
