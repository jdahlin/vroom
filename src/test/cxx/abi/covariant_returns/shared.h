struct Object {
    int object = 1;
    virtual int tag() const { return 10; }
    virtual ~Object() = default;
};

struct CodeModule {
    int code = 2;
    virtual ~CodeModule() = default;
    virtual CodeModule *self();
    virtual CodeModule &reference();
    virtual CodeModule *none();
};

/* CodeModule is at a nonzero offset: each override needs its result
   adjusted */
struct Module : Object, CodeModule {
    int module = 3;
    Module *self() override;
    Module &reference() override;
    Module *none() override;
};

struct Extra {
    int extra = 4;
    virtual void pad() {}
};

/* a second level, with Module itself at a nonzero offset */
struct Plugin : Extra, Module {
    int plugin = 5;
    Plugin *self() override;
    Plugin *none() override;
};

/* the overridden function's class is a secondary base */
struct Factory {
    int factory = 6;
    virtual CodeModule *make();
};

struct Maker : Extra, Factory {
    Module product;
    Module *make() override;
};

CodeModule *make_module();
CodeModule *make_plugin();
Factory *make_maker();
int use(CodeModule *m);
