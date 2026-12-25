/* [temp.inst]/11 as clang has it: destroying an object whose destructor is trivial needs none of its bases' virtual
   functions, so that Holder<Page>::trace, which needs Page complete, is not instantiated */
struct Visitor;
struct Mixin {
    virtual int trace(Visitor *) const { return 0; }
};
class Page;
template <class T> struct Pointer {
    T *p;
    explicit Pointer(T *p) : p(p) {}
};
template <class T> struct Holder : Mixin {
    explicit Holder(T &t) : held(&t) {}
    int trace(Visitor *) const override { return sizeof(T); }
    Pointer<T> held;
};
struct Controller : Holder<Page> {
    explicit Controller(Page &page);
    int trace(Visitor *) const override;
};
struct Special : Controller {
    explicit Special(Page &page) : Controller(page) {}
    int trace(Visitor *v) const override { return Controller::trace(v) + 1; }
};
struct Owner {
    Controller controller;
    explicit Owner(Page &page) : controller(page) {}
};
/* (analysed, and not emitted: Controller's constructor is another unit's) */
[[maybe_unused]] static void destroy(Controller *c)
{
    c->~Controller();
}
[[maybe_unused]] static int whole(Page &page)
{
    Special special(page);
    Owner owner(page);
    return special.trace(nullptr) + owner.controller.trace(nullptr);
}
/* a class constructed by another unit, whose implicit destructor is defined here and does something */
struct Destroyed {
    ~Destroyed() {}
};
struct Popup : Holder<Page> {
    explicit Popup(Page &page);
    int trace(Visitor *) const override;
    Destroyed member;
};
[[maybe_unused]] static int popup(Page &page)
{
    struct Local final : Popup {
        explicit Local(Page &page) : Popup(page) {}
    };
    Local local(page);
    return local.trace(nullptr);
}
/* one that is complete has its virtual functions */
class Book
{
    int pages[5];
};
struct Reader : Holder<Book> {
    explicit Reader(Book &book) : Holder(book) {}
};
int main()
{
    Book book;
    Reader reader(book);
    const Mixin &mixin = reader;
    return mixin.trace(nullptr) != sizeof(int) * 5;
}
