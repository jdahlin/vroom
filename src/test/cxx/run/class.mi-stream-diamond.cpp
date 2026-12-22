/* [class.mi], [abi:vtable]: the shape of the C++ library's streams: a
   virtual base template that derives from a polymorphic class, shared by
   the two halves of a diamond. */
extern "C" int printf(const char *, ...);

struct ios_base {
    virtual ~ios_base() { printf("~ios_base\n"); }
    int flags = 3;
    virtual int kind() const { return 0; }
};
template <class C, class T> struct basic_ios : ios_base {
    C fill_;
    int tied = 7;
    basic_ios() : fill_('x') { printf("ios(%c)\n", fill_); }
    explicit basic_ios(C c) : fill_(c) { printf("ios %c\n", fill_); }
    ~basic_ios() override { printf("~ios\n"); }
    C fill() const { return fill_; }
    int kind() const override { return 1; }
};
struct traits {};
template <class C, class T = traits>
struct basic_istream : virtual public basic_ios<C, T> {
    int gcount;
    basic_istream() : basic_ios<C, T>('i'), gcount(11) { printf("is %d\n", this->kind()); }
    ~basic_istream() override { printf("~is %d\n", this->kind()); }
    int kind() const override { return 2; }
    virtual int get() { return gcount + this->tied; }
};
template <class C, class T = traits>
struct basic_ostream : virtual public basic_ios<C, T> {
    long written;
    basic_ostream() : basic_ios<C, T>('o'), written(5) { printf("os %d\n", this->kind()); }
    ~basic_ostream() override { printf("~os %d\n", this->kind()); }
    virtual long put(C c) { return written + c + this->fill(); }
};
template <class C, class T = traits>
struct basic_iostream : public basic_istream<C, T>, public basic_ostream<C, T> {
    int own = 9;
    basic_iostream() : basic_ios<C, T>('b') { printf("io %d\n", this->kind()); }
    ~basic_iostream() override { printf("~io %d\n", this->kind()); }
    int kind() const override { return own; }
    long put(C c) override { return -c; }
};
typedef basic_istream<char> istream;
typedef basic_ostream<char> ostream;
typedef basic_iostream<char> iostream;

int through_ios(basic_ios<char, traits> &b) { return b.kind() * 100 + b.fill() + b.flags; }
int through_base(const ios_base *b) { return b->kind(); }
long put(ostream &o) { return o.put('a'); }
int get(istream *i) { return i->get() + i->flags; }
basic_ios<char, traits> *up(ostream *o) { return o; }

int main()
{
    /* one virtual base for the two halves */
    printf("%d\n", sizeof(iostream) < sizeof(istream) + sizeof(ostream));
    {
        ostream o;
        printf("%ld %d %d %c\n", put(o), through_ios(o), through_base(&o), o.fill());
        istream i;
        printf("%d %d %d\n", get(&i), through_ios(i), through_base(&i));
    }
    {
        iostream io;
        printf("%ld %d %d %d %c\n", put(io), get(&io), through_ios(io), through_base(&io), io.fill());
        ostream &o = io;
        o.tied = 40;
        printf("%d %d %d\n", io.tied, get(&io), up(&o)->tied);
    }
    printf("%d\n", up(0) == 0);
    return 0;
}
