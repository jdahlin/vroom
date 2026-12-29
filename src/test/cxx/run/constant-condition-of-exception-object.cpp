//% flags -fexceptions
/* [except.throw]/3: the exception object a handler's parameter names is no
   constant, also where a condition of the function called asks for one
   ([ext:clang_diagnose_if]) */
struct error {
    explicit error(const char *text) : text(text) {}
    error(const error &e) : text(e.text) {}
    virtual ~error() {}
    virtual const char *what() const { return text; }
    const char *text;
};
struct text {
    text &operator=(const char *s) { return assign(s); }
    text &assign(const char *s)
        __attribute__((diagnose_if(s == nullptr, "null", "warning")))
    {
        first = s[0];
        return *this;
    }
    char first = 0;
};
int main()
{
    text got;
    try {
        throw error("x");
    } catch (const error &e) {
        got = e.what();
        got.assign(e.text);
        if (__builtin_constant_p(e.text))
            return 2;
    }
    return got.first == 'x' ? 0 : 1;
}
