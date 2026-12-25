/* no field: a comment; class DeclarationRules */
class DeferredMembers;

class DeclarationRules
{
  public:
    explicit DeclarationRules(Context &context) : context(context)
    {
    }
    Checked named(SyntaxElement written, bool placeholder = false);
    [[nodiscard]] bool one(Optional<Scope> at) const;
    Checked clause(SyntaxElement written, DeclaratorPlace place = {});
    struct NamedType {
        bool pack = false;
    };
    enum class Of : uint8_t { Declaration, Friend };
    static constexpr int most = 4;
    bool reads(int place) const
    {
        bool local = place != 0;
        return local;
    }
    /* its only state */
    Context &context;
    bool module_missing = false; /* state; */

  private:
    Optional<DeferredMembers &> deferred;
    const Scope around = context.scope();
    ScratchFrame<Type> types{context.scratch};
};

struct AfterIt {
    bool field = false;
};
