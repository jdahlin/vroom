/*
 * sema/field-type.h: the handle sema::Field ([class.mem]), complete above
 * semantic_analysis.  Included by sema.h; inline definitions in sema/field.h.
 */
#ifndef VCC_FRONTEND_CPLUSPLUS_SEMA_FIELD_TYPE_H
#define VCC_FRONTEND_CPLUSPLUS_SEMA_FIELD_TYPE_H

namespace cplusplus::sema
{

/* [class.mem]: a non-static data member, or an unnamed bit-field */
class Field : public Declared
{
  public:
    Field() = default;
    friend bool operator==(Field a, Field b)
    {
        return a.id == b.id;
    }
    bool bit_field() const;
    /* [class.bit]/2: padding, and no member */
    bool unnamed_bit_field() const;
    bool mutable_member() const;
    /* [[no_unique_address]] */
    bool no_unique_address() const;
    /* [class.mem]: a default member initializer is written for it */
    bool has_default_initializer() const;

  private:
    friend struct DataMemberSteps;
    friend class cplusplus::SemanticAnalysis;
    using Declared::Declared;
};

} // namespace cplusplus::sema

#endif
