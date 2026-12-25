/*
 * dyn.h: the state of an x86-64 or arm64 dynamic executable's link: PLT, GOT,
 * .dynsym, .dynstr and versions (dynamic-executable.cpp).
 */
#ifndef VCC_LD_DYN_H
#define VCC_LD_DYN_H
inline constexpr auto NRESERVED = 18;

namespace ld
{
struct NeedVer {
    uint32_t dso, name, hash;
    uint16_t other;
};
/* an ifunc defined in the link, with a PLT entry and an IRELATIVE relocation: a global (object LD_NONE, symbol its id) or a local of an object */
struct DynIfunc {
    uint32_t object, symbol;
};
/* Per-link x86-64 executable dynamic sections and import bookkeeping. */
struct DynamicExecutable {
    bool dynexe, deflayout;
    bool shlib; /* -shared without a script (x86-64): dynexe's machinery,
                 * exported definitions preemptible */
    uint64_t image_base;
    uint32_t def_nph;
    uint32_t interp_isec, plt_isec, gotplt_isec, relaplt_isec, verneed_isec,
        copy_isec;
    VVEC(uint32_t) plts, xdsyms; /* PLT order and .dynsym order */
    VVEC(ld::DynIfunc) ifuncs;   /* PLT entries after plts' (ifunc.cpp) */
    uint32_t xsymndx, xgh_nb, xgh_mw;
    VVEC(char) xstr;             /* .dynstr bytes */
    VVEC(uint32_t) xstr_offsets; /* the strings in it, for xstr_index */
    common::StringIndex xstr_index;
    uint32_t *xname, *xhash;
    uint16_t *xver;
    VVEC(ld::NeedVer) needvers;
    VVEC(uint32_t) needed;
    uint32_t nverneed, nxdyn;
    uint32_t rpath; /* the DT_RUNPATH string */
    uint8_t *xexport;
    uint32_t reserved_g[NRESERVED],
        dl_prev; /* linker symbols and layout predecessor */
};

} // namespace ld
#endif
