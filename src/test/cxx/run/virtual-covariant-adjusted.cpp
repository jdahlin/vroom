/* [class.virtual]/8, [abi:vtable-components]: covariant returns whose base
   is at a nonzero offset: a new slot, return-adjusting thunks (null stays
   null), combined with this adjustment in secondary tables and across a
   virtual base */
#include <stdio.h>

struct Object {
    int object = 1;
    virtual int tag() const { return 10; }
};
struct CodeModule {
    int code = 2;
    virtual CodeModule *self() { return this; }
    virtual CodeModule &reference() { return *this; }
    virtual CodeModule *maybe(bool yes) { return yes ? this : nullptr; }
    virtual CodeModule *pure() = 0;
};
struct Module : Object, CodeModule {
    int module = 3;
    Module *self() override { return this; }
    Module &reference() override { return *this; }
    Module *maybe(bool yes) override { return yes ? this : nullptr; }
    Module *pure() override { return this; }
};
/* inherits Module's slots and thunks */
struct Quiet : Module {
    int quiet = 8;
};
struct Extra {
    int extra = 4;
    virtual void pad() {}
};
struct Plugin : Extra, Module {
    int plugin = 5;
    Plugin *self() override { return this; }
    Plugin *maybe(bool yes) final { return yes ? this : nullptr; }
};
struct Deeper : Plugin {
    int deeper = 6;
    Deeper *self() override { return this; }
};

/* a plain class result, no virtual functions */
struct Head {
    int head = 1;
};
struct Data {
    int data = 9;
};
struct Both : Head, Data {
};
struct Source {
    Both both;
    virtual Data *get() { return nullptr; }
};
struct Derived : Source {
    Both *get() override { return &both; }
};

/* the overrider behind a virtual base */
struct Base {
    int base = 7;
    virtual CodeModule *make() { return nullptr; }
};
struct Left : virtual Base {
    int left = 0;
    Module product;
    Module *make() override { return &product; }
};

/* constant evaluation adjusts the result too */
struct Number {
    int number = 2;
    constexpr virtual Number *self() { return this; }
};
struct Padded {
    int padding = 5;
    virtual void nothing() {}
};
struct Padded_number : Padded, Number {
    constexpr Padded_number *self() override { return this; }
};
constexpr int evaluated()
{
    Padded_number n;
    Number *base = &n;
    return base->self()->number * 10 + (base->self() == base);
}
static_assert(evaluated() == 21);

static int use(CodeModule *m)
{
    CodeModule *none = m->maybe(false);
    return m->self()->code * 1000 + m->reference().code * 100 +
           m->maybe(true)->code * 10 + (none == nullptr) +
           (m->self() == m) * 10000 + (m->pure() == m) * 100000;
}

static int use_module(Module *m)
{
    return m->self()->module * 100 + m->reference().object * 10 +
           (m->maybe(false) == nullptr) + (m->maybe(true) == m) * 1000;
}

int main()
{
    Module module;
    Quiet quiet;
    Plugin plugin;
    Deeper deeper;
    printf("%d %d %d %d\n", use(&module), use(&quiet), use(&plugin),
           use(&deeper));
    printf("%d %d %d %d\n", use_module(&module), use_module(&quiet),
           use_module(&plugin), use_module(&deeper));
    Plugin *p = &deeper;
    printf("%d %d %d\n", p->self()->plugin, p->self() == p,
           p->maybe(false) == nullptr);
    printf("%d\n", deeper.self()->deeper);
    /* through pointers to members */
    Module *(Module::*own)() = &Module::self;
    CodeModule *(CodeModule::*inherited)() = &CodeModule::self;
    CodeModule *as_base = &plugin;
    printf("%d %d %d\n", (plugin.*own)()->module,
           (as_base->*inherited)()->code, (as_base->*inherited)() == as_base);
    printf("%d\n", evaluated());
    Derived derived;
    Source *source = &derived;
    printf("%d %d\n", source->get()->data, derived.get()->head);
    Left left;
    Base *base = &left;
    printf("%d %d %d\n", base->make()->code, left.make()->module,
           base->make() == static_cast<CodeModule *>(&left.product));
    return 0;
}
