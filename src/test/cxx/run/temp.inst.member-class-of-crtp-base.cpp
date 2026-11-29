/* [temp.inst]/2: a nested-name-specifier needs the member class of the CRTP
   base complete while the derived class is being defined */
template <class Impl> struct base {
    struct result {
        struct declaration {
            int value;
        };
        declaration first;
    };
};
struct parser : base<parser> {
    int read(const result::declaration *d)
    {
        return d->value;
    }
};

int main()
{
    parser p;
    parser::result::declaration d{5};
    return p.read(&d) != 5;
}
