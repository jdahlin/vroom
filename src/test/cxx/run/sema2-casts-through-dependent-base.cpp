/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.dep]/3: in a class template, whether a cast or conversion between
   the class and another is one between a base and a derived class is for its
   dependent base to say in each specialization */
struct Item { int k = 1; virtual ~Item() = default; };
struct Other { int o = 2; };
struct Base : Other, Item {};
template <class TBase> struct String : TBase {
    int string = 5;
    static int sort(const Item *first) {
        const String *p = static_cast<const String *>(first);
        const String &r = static_cast<const String &>(*first);
        const String *q = (const String *)first;
        return p->string + r.string + q->string + p->k;
    }
    int up() {
        const Item *i = static_cast<const Item *>(this);
        Item &j = static_cast<Item &>(*this);
        Item *m = this;
        const Item &n = *this;
        return i->k + j.k + m->k + n.k;
    }
    int down(Item *x) { return static_cast<String *>(x)->string; }
};
int main() {
    String<Base> s;
    return (String<Base>::sort(&s) - 16) + (s.up() - 4) + (s.down(&s) - 5);
}
