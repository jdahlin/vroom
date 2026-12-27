/*
 * dso.h: a shared object vlink links against: its dynamic symbols,
 * versions and soname, read by dso.cpp.
 */
#ifndef VCC_LD_DSO_H
#define VCC_LD_DSO_H

namespace ld
{
struct Dso {
    const char *path, *soname;
    const char *identity; /* DT_SONAME, else the path: read once in a link */
    const uint8_t *buf;
    size_t size;
    const ld::ElfSymbol *dsym;
    uint32_t ndsym;
    const char *dstr;
    uint64_t dstrsz;
    const uint16_t *versym; /* per .dynsym entry, or NULL */
    const char **vername;   /* verdef index -> name (NULL: none) */
    uint32_t nver;
    uint16_t machine; /* e_machine */
    bool as_needed;
    std::atomic<bool> used; /* some symbol resolved to it */
};

/* name -> first default-version definition among the shared objects */
struct DsoSym {
    uint32_t dso, idx;
};
struct DsoState {
    ld::Vector<ld::Dso *> dsos;
    ld::RegionMap<common::StringKey, ld::DsoSym> symbols;
};

using InputVector = ld::Vector<ld::InputArgument>;
struct Context;
VPRIV void dso_add(ld::Context *, const char *, const uint8_t *, size_t, bool);
VPRIV const ld::DsoSym *dso_lookup(ld::Context *, const char *);
VPRIV const char *dso_vername(const ld::Dso *, uint32_t);
VPRIV void input_expand(ld::Context *, ld::InputVector *, ld::InputArgument,
                        int);
VPRIV const char *library_find(ld::Context *, const char *);

} // namespace ld
#endif
