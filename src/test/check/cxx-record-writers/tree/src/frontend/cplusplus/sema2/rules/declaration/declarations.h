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
    void (*after)();
    alignas(8) int depth;
    struct {
        bool in;
    } state;
    struct Kept {
        bool in;
    } kept;
    struct NamedType latest;
    [[maybe_unused]] bool (DeclarationRules::*step)(int);
    decltype(sizeof(int)) size;
    struct Later;
    enum class Mode : uint8_t;
    [[gnu::cold]] Failed refuse(SyntaxElement at);
    bool operator()(int at) const;
    bool operator==(const DeclarationRules &other) const = default;
    template <typename T> void each(T &&visit);
};

struct AfterIt {
    bool field = false;
};
