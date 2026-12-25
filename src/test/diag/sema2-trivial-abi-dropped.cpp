/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [ext:gnu_attributes] trivial_abi is dropped, with a warning, from a class
   that is dynamic, holds an object not trivial for calls or cannot be
   copied or moved; clang then passes one without copy, move or destructor
   of its own as its members are, which is refused */
struct Owner {
    int v;
    ~Owner();
};
struct __attribute__((trivial_abi)) Dropped {
    Owner o;
};
struct [[clang::trivial_abi]] Dynamic {
    virtual ~Dynamic();
};
struct [[clang::trivial_abi]] Pinned {
    Pinned();
    Pinned(const Pinned &) = delete;
    ~Pinned();
};
struct Holder {
    Dropped d;
};
void dynamic(Dynamic) {}
void pinned(Pinned) {}
int dropped(Dropped d) { return d.o.v; }
int holder(Holder h) { return h.d.o.v; }
