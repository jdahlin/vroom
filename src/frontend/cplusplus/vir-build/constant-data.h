/* constant-data.h: which semantic nodes are constant data, address constants or
   references to objects of static storage ([expr.const], [basic.start.static]),
   the unit's questions of the tree alone (no C AST) */
#pragma once

#include "frontend/cplusplus/sema.h"

namespace cplusplus::codegen
{

class ConstantData
{
  public:
    explicit ConstantData(const SemanticAnalysis &a) : analysis(a)
    {
    }
    /* whether a static variable's initializer (0: none) is data */
    bool static_initialized(uint32_t n) const
    {
        return !n || constant_initializer(n);
    }
    /* whether the initializer n is constant data */
    bool constant_initializer(uint32_t n) const;
    /* [basic.start.dynamic], [dcl.constinit]/1: whether the thread-local
       variable e needs the _ZTW wrapper and _ZTH function (it is destroyed
       or its initializer is not constant data) */
    bool needs_thread_wrapper(EntityIndex e) const;
    /* [impl.clang]: a definition with constant initialization other
       translation units may name through _ZTW (its wrapper only returns the
       object); not an inline variable's, nor on Darwin */
    bool exports_thread_wrapper(EntityIndex e, bool darwin) const;
    bool wide_constant_arithmetic(uint32_t n) const;
    bool address_constant(uint32_t n) const;
    bool static_lvalue(uint32_t n) const;
    bool constant_offset(uint32_t n) const;
    bool folded_read(const SemanticNode &x) const;
    uint32_t constant_reference_referent(EntityIndex e) const;
    bool constant_extended_temporary(uint32_t binding) const;
    uint32_t cast_temporary(uint32_t glvalue, uint32_t &materialized) const;
    uint32_t temporary_of_member(uint32_t glvalue) const;
    bool member_pointer_value(uint32_t n, EntityIndex &member,
                              int64_t &adjustment,
                              Optional<bool &> variable = {}) const;

  private:
    const SemanticAnalysis &analysis;
    const struct Type &record(QualifiedType t) const
    {
        return analysis.type_table[t.unqualified()];
    }
    const SemanticNode &node(uint32_t n) const
    {
        return analysis.semantics[n];
    }
    bool is_glvalue(const SemanticNode &n) const
    {
        return n.category != ValueCategory::Prvalue;
    }
    bool reference_type(QualifiedType t) const;
};

} // namespace cplusplus::codegen
