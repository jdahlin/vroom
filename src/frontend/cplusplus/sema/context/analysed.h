/*
 * analysed.h: what a rule returns (doc/PLAN-sema.md, "Results of
 * analysis"): the analysed entity, or why there is none.  Both reasons
 * come after a diagnostic, which the rule that failed reported:
 * - Diagnosed: the program is ill-formed (Context::ill_formed);
 * - Unsupported: sema has no rule yet for what is written
 *   (Context::not_yet), a refusal, never a guess.
 * A caller that cannot go on passes the failure up unchanged
 * (`return value.failure();`); one that can go on (a recovery point)
 * discards it with `(void)`.
 */
#pragma once

namespace cplusplus::sema
{

enum class Failure : uint8_t { Diagnosed, Unsupported };

/* [impl.sema] a failure, reported; it makes an Analysed of any type.
   `origin` names the report it stems from (Diagnostics::record), 0 for one
   without: passing a Failed on keeps it */
struct Failed {
    // NOLINTNEXTLINE(google-explicit-constructor): a kind alone is a failure
    constexpr Failed(Failure why = Failure::Diagnosed, uint32_t origin = 0)
        : why(why), origin(origin)
    {
    }
    /* (an AnalysedState keeps it in 31 bits) */
    static constexpr uint32_t last_origin = UINT32_MAX >> 1;
    Failure why;
    uint32_t origin;
};

/* a value, or how there is none */
template <class T> struct AnalysedState {
    constexpr AnalysedState(const T &value) : result(value)
    {
    }
    constexpr AnalysedState(Failed failed) : how(failed)
    {
    }
    constexpr Failed failure() const
    {
        return how;
    }
    Optional<T> result;
    Failed how{Failure::Diagnosed};
};
/* OPTIMIZATION: a handle's failure is in the handle, its kind the lowest bit
   and its origin the 31 above: what nearly every rule on expressions returns is
   two words, in registers */
template <HasOwnNone T> struct AnalysedState<T> {
    constexpr AnalysedState(const T &value) : result(value)
    {
    }
    static_assert(static_cast<uint32_t>(Failure::Diagnosed) == 0 &&
                  static_cast<uint32_t>(Failure::Unsupported) == 1);
    constexpr AnalysedState(Failed failed)
        : result(Optional<T>::none_with(failed.origin << 1 |
                                        static_cast<uint32_t>(failed.why)))
    {
        VCHECK(failed.origin <= Failed::last_origin);
    }
    constexpr Failed failure() const
    {
        uint32_t number = result.none_number();
        return {static_cast<Failure>(number & 1), number >> 1};
    }
    Optional<T> result;
};

template <class T> class [[nodiscard]] Analysed
{
  public:
    // NOLINTNEXTLINE(google-explicit-constructor): a rule returns its value
    constexpr Analysed(const T &value) : state(value)
    {
    }
    // NOLINTNEXTLINE(google-explicit-constructor): or how it failed
    /* a node `new (context)` made (expression-nodes.h): converted to T,
       which appends it */
    template <class Node>
        requires std::is_convertible_v<Node *, T>
    Analysed(Node *made) : state(T(made))
    {
    }
    constexpr Analysed(Failed failed) : state(failed)
    {
    }
    explicit constexpr operator bool() const
    {
        return bool(state.result);
    }
    /* (as T's Optional has it: a reference into this one, or a small value;
       a temporary's is a value) */
    constexpr decltype(auto) operator*() const &
    {
        return *state.result;
    }
    constexpr T operator*() const &&
    {
        return *state.result;
    }
    constexpr const T *operator->() const
    {
        return state.result.operator->();
    }
    /* the value, changed where it is: for one too large to copy */
    constexpr T &in_place()
    {
        return state.result.in_place();
    }
    /* (the value, as an Optional, for a consumer that only asks whether
       there is one) */
    constexpr Optional<T> value() const
    {
        return state.result;
    }
    /* why there is no value */
    constexpr Failed failure() const
    {
        VCHECK(!state.result);
        return state.failure();
    }
    constexpr bool diagnosed() const
    {
        return !state.result && state.failure().why == Failure::Diagnosed;
    }
    constexpr bool unsupported() const
    {
        return !state.result && state.failure().why == Failure::Unsupported;
    }

  private:
    AnalysedState<T> state;
};

/* what a rule that only checks returns: done, or how it failed.
   (OPTIMIZATION: one word, made whole: nearly every rule returns one, and
   its caller, which tests it at once, waited for a flag and a kind stored a
   byte each) */
struct Done {};
inline constexpr Done done{};

template <> class [[nodiscard]] Analysed<Done>
{
  public:
    // NOLINTNEXTLINE(google-explicit-constructor): a rule returns done
    constexpr Analysed(Done)
    {
    }
    // NOLINTNEXTLINE(google-explicit-constructor): or how it failed
    constexpr Analysed(Failed failed)
        : how(failed_bit | uint64_t{static_cast<uint8_t>(failed.why)} << 1 |
              uint64_t{failed.origin} << 32)
    {
    }
    explicit constexpr operator bool() const
    {
        return !how;
    }
    constexpr Failed failure() const
    {
        VCHECK(how);
        return {static_cast<Failure>(how >> 1 & 1),
                static_cast<uint32_t>(how >> 32)};
    }
    constexpr bool diagnosed() const
    {
        return how && failure().why == Failure::Diagnosed;
    }
    constexpr bool unsupported() const
    {
        return how && failure().why == Failure::Unsupported;
    }

  private:
    static constexpr uint64_t failed_bit = 1;
    /* 0: done; else failed_bit, the kind above it, the origin in the upper
       half */
    uint64_t how = 0;
};
using Checked = Analysed<Done>;

/* the failures of parts analysed independently of each other
   (doc/PLAN-sema-recovery.md, "Recovery boundaries"): a refusal before a
   diagnosed error, which the suites leave a unit with a refusal unjudged by.
   A rule goes on to the next part only when no Trap is open
   ([temp.deduct]/7: substitution stops at the first failure) */
class Failures
{
  public:
    void add(Failed failed)
    {
        /* (the first of the worst kind: its origin stands for all) */
        if (!any || (failed.why == Failure::Unsupported &&
                     how.why != Failure::Unsupported))
            how = failed;
        any = true;
    }
    /* a part's result, failed or not */
    template <class T> void add(const Analysed<T> &part)
    {
        if (!part)
            add(part.failure());
    }
    explicit operator bool() const
    {
        return any;
    }
    Failed failed() const
    {
        VCHECK(any);
        return how;
    }

  private:
    bool any = false;
    Failed how{Failure::Diagnosed};
};

/* (a handle's failure comes back as it was put in, at both ends) */
constexpr bool keeps_failure(Failure why, uint32_t origin)
{
    const Failed kept = Analysed<Type>(Failed(why, origin)).failure();
    return kept.why == why && kept.origin == origin;
}
static_assert(HasOwnNone<Type> || HasOwnNone<Expression>);
static_assert(keeps_failure(Failure::Diagnosed, 0) &&
              keeps_failure(Failure::Unsupported, 0) &&
              keeps_failure(Failure::Diagnosed, Failed::last_origin) &&
              keeps_failure(Failure::Unsupported, Failed::last_origin));

/* an earlier failure and a part analysed after it, merged */
template <class T> Failed worse(Failed so_far, const Analysed<T> &next)
{
    Failures failures;
    failures.add(so_far);
    failures.add(next);
    return failures.failed();
}

/* the poison of an operation's operands: none when all of them are there,
   else the failure the operation passes on in place of a result */
template <class... Parts>
Optional<Failed> poisoned(const Analysed<Parts> &...parts)
{
    Failures failures;
    (failures.add(parts), ...);
    if (failures)
        return failures.failed();
    return none_value;
}

} // namespace cplusplus::sema
