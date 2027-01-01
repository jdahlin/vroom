/*
 * spelling.h: [impl.clang] the errors of a name that lookup finds no
 * declaration of: "did you mean" the closest one that is visible there, and
 * the header of the library that declares it.
 */
#pragma once

namespace cplusplus::sema
{

class SpellingRules
{
  public:
    /* what can stand where the name is */
    enum class Wanted : uint8_t {
        Value,
        Type,
        Template,
        Namespace,
        /* of a region, whatever it is */
        Member,
        /* ... by a using-declaration, a type too */
        Introduced,
    };

    explicit SpellingRules(Context &context) : context(context)
    {
    }
    /* nothing visible in the innermost scope has the name `id`; `message`
       says so */
    [[gnu::cold]] Failed undeclared(SyntaxElement id, const char *rule,
                                    const char *message, Wanted what);
    /* ... nothing in `region` */
    [[gnu::cold]] Failed not_member(SyntaxElement id, QualifiedRegion region,
                                    const char *rule, const char *message,
                                    Wanted what);

  private:
    void visible();
    void members(Scope region);
    void members_and_bases(Class of, uint32_t depth);
    void keywords();
    bool fits(Declaration d) const;
    bool takes_arguments(Declaration d) const;
    Failed report(const char *rule, const char *message);

    Context &context;
    Wanted wanted = Wanted::Value;
    /* the name is called */
    bool called = false;
    /* ... with so many arguments, which clang asks of an unqualified name's
       corrections only */
    Optional<uint32_t> arguments;
    Optional<Location> at;
    Optional<Name> written;
    frontend::SpellingSearch search;
    Optional<Declaration> meant;
};

} // namespace cplusplus::sema
