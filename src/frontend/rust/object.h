/*
 * object.h: the object being made: its symbols, functions' bodies as VIR and
 * data as bytes, in the code generator's unit (frontend/c/ast-builder.h).
 */
#ifndef VCC_FRONTEND_RUST_OBJECT_H
#define VCC_FRONTEND_RUST_OBJECT_H

namespace rust
{

/* the code generator's number of a symbol; 0: none */
using Symbol = uint32_t;

/* the bytes of a static and the addresses in them */
struct StaticData {
    OwnedArray<uint8_t> bytes;
    OwnedArray<cc::RawRelocation> addresses;
    /* what is no literal is run (CrateLowering::run) */
    bool is_run = false;
    /* ... and a panic there is no error */
    bool may_fail = false;
    /* a static item's, which a `&mut` may be in */
    bool is_static = false;
};

class ObjectUnit
{
  public:
    explicit ObjectUnit(cc::Unit &of) : unit(of)
    {
    }
    vir::Target target() const;
    bool is_windows() const;
    /* -fvir-verify */
    bool verifies() const;
    /* -O0: overflow is checked, as rustc's debug builds do */

    Symbol define_function(const OwnedArray<char> &name, bool is_global);
    /* the instructions that the function may have, by C's names (x86-64) */
    void allow(Symbol function, const OwnedArray<char> &features);
    /* is_weak: its address is null if nothing defines it */
    Symbol declare_function(const OwnedArray<char> &name, bool is_weak = false);
    void function_body(Symbol function, const vir::Function &body,
                       const codegen::gen::NamedBlocks &named);
    /* a function's body, or null; until the next is added */
    const vir::Function *function(Symbol symbol) const;
    /* the number of an asm whose text is whole, with that many operands that
       are results and that are read; with labels, it is C's extended asm */
    uint32_t assembly(std::string_view text, uint32_t results, uint32_t reads,
                      uint32_t label_count, bool is_volatile);
    /* a text that is in no function */
    void file_assembly(std::string_view text);
    /* what reads the functions' exception tables */
    void personality(Symbol function);
    bool data(Symbol symbol, cc::RawData &out) const;
    std::string_view name(Symbol symbol) const;
    /* a string literal's bytes */
    Symbol string(List<uint8_t> text);
    Symbol define_data(const OwnedArray<char> &name, const StaticData &data,
                       uint32_t align, bool is_global, bool is_constant);
    /* ... in two steps: its value may have its address */
    Symbol begin_data(const OwnedArray<char> &name, uint64_t size,
                      uint32_t align, bool is_global, bool is_constant);
    void end_data(Symbol s, const StaticData &data, bool is_constant);
    Symbol declare_data(const OwnedArray<char> &name, uint64_t size,
                        uint32_t align);
    /* section: empty for the usual; is_kept: also if nothing refers to it */
    void place(Symbol s, std::string_view section, bool is_weak, bool is_kept);
    void align(Symbol s, uint32_t bytes);
    /* each thread has its own: thread_model says how it is found */
    void make_thread(Symbol s);
    int thread_model(bool is_defined) const;

  private:
    cc::Unit &unit;
};

} // namespace rust
#endif
