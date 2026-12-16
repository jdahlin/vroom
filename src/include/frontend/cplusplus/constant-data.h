/* constant-data.h: which variables are initialized before the program runs
   ([basic.start.static]) and their bytes: one question, since an initializer
   is constant data exactly when its bytes can be built (no C AST) */
#pragma once

#include "frontend/cplusplus/raw-object.h"
#include "frontend/cplusplus/sema.h"
#include "frontend/cplusplus/vtable-layout.h"

namespace cplusplus
{

class ConstantData
{
  public:
    ConstantData(SemanticAnalysis &evaluator, const VtableLayout &vtable_layout,
                 bool x86_64, bool microsoft)
        : analysis(evaluator), evaluator(evaluator),
          vtable_layout(vtable_layout), x86_64(x86_64), microsoft(microsoft)
    {
    }
    /* whether variable e's initializer (0: none) is constant data */
    bool static_initialized(EntityIndex e, SemanticIndex definition)
    {
        return !definition || verdict(e, definition) != Verdict::RunTime;
    }
    /* the bytes of an object of type `object` initialized by `definition`
       (variable's own, or a temporary it extends): from the expression as
       written, else from the value the evaluator finds; false: code
       initializes it */
    bool build(QualifiedType object, SemanticIndex definition,
               EntityIndex variable, RawObject &out);
    /* the zero-initialized object of that type: zero bits, but -1 at each
       pointer to data member */
    bool null_object(QualifiedType object, RawObject &out) const;
    /* [basic.start.dynamic], [dcl.constinit]/1: whether the thread-local
       variable e needs the _ZTW wrapper and _ZTH function (it is destroyed
       or its initializer is not constant data) */
    bool needs_thread_wrapper(EntityIndex e);
    /* [impl.clang]: a definition with constant initialization other
       translation units may name through _ZTW (its wrapper only returns the
       object); not an inline variable's, nor on Darwin */
    bool exports_thread_wrapper(EntityIndex e, bool darwin);
    /* the glvalue a reference variable e is bound to, when it names an
       object at an address known before the program runs; 0 otherwise */
    SemanticIndex constant_reference_referent(EntityIndex e);
    /* [basic.start.static]/2: whether the reference variable e is bound to a
       temporary whose initializer is constant data ([class.temporary]/6: the
       temporary is constant-initialized too); one with a destructor is
       registered at start-up, so not this */
    bool constant_extended_temporary(EntityIndex e);
    SemanticIndex cast_temporary(SemanticIndex glvalue,
                                 SemanticIndex &materialized) const;
    SemanticIndex temporary_of_member(SemanticIndex glvalue) const;

  private:
    /* Building: being asked for (a temporary that holds the address of the
       reference extending it); AsWritten: the expression names the bytes,
       not only its value */
    enum class Verdict : uint8_t {
        Unknown,
        Building,
        RunTime,
        Evaluated,
        AsWritten
    };
    const SemanticAnalysis &analysis;
    /* the same analysis, to evaluate an expression (it is not const) */
    SemanticAnalysis &evaluator;
    const VtableLayout &vtable_layout;
    /* long double is x87 extended, else binary128 or a double; the virtual
       flag of a member function pointer is in ptr, else in adj */
    bool x86_64;
    bool microsoft;
    /* each variable's initializer, and the temporary its reference extends */
    OwnedArray<Verdict, EntityIndex> initializers;
    OwnedArray<Verdict, EntityIndex> temporaries;
    /* how many verdicts are being found, and whether one of them took
       another that is for granted: then only the outermost is remembered */
    uint32_t building = 0;
    bool took_for_granted = false;
    /* a part of the address asked for depends on
       __builtin_is_constant_evaluated */
    bool differs_at_run_time = false;

    const struct Type &record(QualifiedType t) const
    {
        return analysis.type_table[t.unqualified()];
    }
    const SemanticNode &node(SemanticIndex n) const
    {
        return analysis.semantics[n];
    }
    bool is_glvalue(const SemanticNode &n) const
    {
        return n.category != ValueCategory::Prvalue;
    }
    bool reference_type(QualifiedType t) const;
    Verdict &remembered(OwnedArray<Verdict, EntityIndex> &of, EntityIndex e);
    Verdict verdict(EntityIndex e, SemanticIndex definition);
    Verdict judged(OwnedArray<Verdict, EntityIndex> &of, EntityIndex e,
                   QualifiedType object, SemanticIndex definition);
    Verdict built(QualifiedType object, SemanticIndex definition,
                  EntityIndex variable, RawObject &out);
    /* the value of a condition or offset in an address */
    bool address_constant(SemanticIndex n, uint64_t &value);
    bool as_written(QualifiedType object, SemanticIndex definition,
                    RawObject &out);
    bool bytes_of(SemanticIndex index, QualifiedType object, uint64_t base,
                  EntityIndex complete, uint64_t at, OwnedArray<uint8_t> &bytes,
                  OwnedArray<RawObjectRelocation> &relocations);
    bool member_pointer_value(SemanticIndex n, EntityIndex &member,
                              int64_t &adjustment) const;
    bool
    member_pointer_bytes(SemanticIndex index, QualifiedType object,
                         uint64_t base, OwnedArray<uint8_t> &bytes,
                         OwnedArray<RawObjectRelocation> &relocations) const;
    bool address_bytes(SemanticIndex index, uint64_t base,
                       OwnedArray<uint8_t> &bytes,
                       OwnedArray<RawObjectRelocation> &relocations);
    bool null_member_pointers(QualifiedType t, uint64_t base,
                              OwnedArray<uint8_t> &bytes) const;
    bool bit_field(SemanticIndex index, const Entity &m, uint64_t base,
                   OwnedArray<uint8_t> &bytes) const;
};

} // namespace cplusplus
