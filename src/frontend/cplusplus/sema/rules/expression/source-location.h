/*
 * source-location.h: [ext:clang_source_location] __builtin_LINE and the
 * other source location builtins.
 */
#pragma once

namespace cplusplus::sema
{

class SourceLocationRules
{
  public:
    explicit SourceLocationRules(Context &context) : context(context)
    {
    }
    /* the builtin where it is written */
    Analysed<Expression> written(ClangSourceLocationExpression e);
    /* __func__ and its like, a primary-expression at `token` */
    Analysed<Expression> predefined(SourceLocationKind which,
                                    SyntaxElement token);
    /* a value of `e` comes from a builtin, which a use of a default
       argument or default member initializer makes again */
    bool names_place(Expression e) const;
    /* [dcl.fct.default]/5: `e`, a default argument or a default member
       initializer, used at `at` in the function being analysed */
    Analysed<Expression> used_at(Expression e, Location at);
    /* ... at the brace that closes the one at `open` */
    Analysed<Expression> used_at_closing_brace(Expression e, Location open);
    /* [temp.inst]: a builtin's value of a template's pattern, in the
       function being instantiated; none: `pattern` is no builtin's */
    Analysed<Optional<Expression>> substituted(Expression pattern);
    /* [class.base.init]/9: a default member initializer naming a place is
       made for each constructor that uses it: `member`'s, now known, for
       those of its class (its enclosing class, of an anonymous union or
       struct); and those of its class for `constructor`, now defined */
    Checked bind_initializer(DataMember member);
    Checked bind_constructor(Function constructor, Location at);
    /* /9 too: a base or member of `of` that `constructor` (none, or
       `implicit`: the implicit default one, or one made as it is)
       default-initializes by a constructor of `made`, whose default
       arguments name the place: the call is made for each */
    Checked bind_construction(Declaration subobject, Class made, Class of,
                              Optional<Function> constructor, bool implicit,
                              Location at);

  private:
    Optional<DeclarationIndex> function_here() const;
    Optional<SourceLocationUse> use_of(ExpressionIndex node) const;
    bool signature_of(Optional<DeclarationIndex> written,
                      Optional<DeclarationIndex> made) const;
    Analysed<Expression> make(SourceLocationKind which, Location written,
                              Location at, Optional<DeclarationIndex> in);
    Analysed<Expression> rebound(Expression e, Location at,
                                 Optional<DeclarationIndex> in);
    Analysed<Expression> string(Location written, const char *text,
                                size_t length);
    Analysed<Expression> named_array(SourceLocationKind which, Location written,
                                     Optional<DeclarationIndex> in);
    Analysed<Expression> object(Location written,
                                const SourcePosition &position,
                                Optional<DeclarationIndex> in);
    Analysed<Class> implementation_class(Location written);
    Checked bind(DataMember member, Class of, Optional<Function> constructor,
                 Location at, Optional<Function> implicit = {});
    Checked bind_members(Class inner, Function constructor, Location at);
    Context &context;
};

/* [lex.string]/5: an ordinary string-literal the implementation makes, of
   type "array of n const char" */
Expression made_string_literal(Context &context, Location at, const char *text,
                               size_t length);

} // namespace cplusplus::sema
