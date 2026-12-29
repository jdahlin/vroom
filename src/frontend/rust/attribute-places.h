#ifndef VROOM_FRONTEND_RUST_ATTRIBUTE_PLACES_H
#define VROOM_FRONTEND_RUST_ATTRIBUTE_PLACES_H
/*
 * attribute-places.h: what an attribute may be on.
 */

/* what an attribute is on, one bit each */
namespace rust::place
{
constexpr uint64_t bit(uint32_t n)
{
    return uint64_t{1} << n;
}
inline constexpr uint64_t Crate = bit(0);
inline constexpr uint64_t Modules = bit(1);
inline constexpr uint64_t Crates = bit(2);
inline constexpr uint64_t Uses = bit(3);
inline constexpr uint64_t Statics = bit(4);
inline constexpr uint64_t Constants = bit(5);
inline constexpr uint64_t Functions = bit(6);
inline constexpr uint64_t ForeignModules = bit(7);
inline constexpr uint64_t Aliases = bit(8);
inline constexpr uint64_t Enums = bit(9);
inline constexpr uint64_t Structs = bit(10);
inline constexpr uint64_t Unions = bit(11);
inline constexpr uint64_t Traits = bit(12);
inline constexpr uint64_t TraitAliases = bit(13);
inline constexpr uint64_t InherentImpls = bit(14);
inline constexpr uint64_t TraitImpls = bit(15);
inline constexpr uint64_t Macros = bit(16);
inline constexpr uint64_t MacroCalls = bit(17);
inline constexpr uint64_t Variants = bit(18);
inline constexpr uint64_t Fields = bit(19);
inline constexpr uint64_t RequiredMethods = bit(20);
inline constexpr uint64_t ProvidedMethods = bit(21);
inline constexpr uint64_t AssociatedTypes = bit(22);
inline constexpr uint64_t AssociatedConstants = bit(23);
inline constexpr uint64_t InherentMethods = bit(24);
inline constexpr uint64_t ImplMethods = bit(25);
inline constexpr uint64_t ForeignFunctions = bit(26);
inline constexpr uint64_t ForeignStatics = bit(27);
inline constexpr uint64_t ForeignTypes = bit(28);
inline constexpr uint64_t Parameters = bit(29);
inline constexpr uint64_t TypeParameters = bit(30);
inline constexpr uint64_t LifetimeParameters = bit(31);
inline constexpr uint64_t ConstantParameters = bit(32);
inline constexpr uint64_t Predicates = bit(33);
inline constexpr uint64_t Statements = bit(34);
inline constexpr uint64_t Expressions = bit(35);
inline constexpr uint64_t Closures = bit(36);
inline constexpr uint64_t Arms = bit(37);
inline constexpr uint64_t PatternFields = bit(38);
inline constexpr uint64_t Everything = bit(39) - 1;
/* an impl's own, which are told apart only here */
inline constexpr uint64_t ImplConstants = AssociatedConstants;
inline constexpr uint64_t ImplTypes = AssociatedTypes;

inline constexpr uint64_t Bodies =
    Functions | InherentMethods | ImplMethods | ProvidedMethods;
inline constexpr uint64_t Methods = Bodies | RequiredMethods;
inline constexpr uint64_t Types = Structs | Enums | Unions;
inline constexpr uint64_t ForeignItems =
    ForeignFunctions | ForeignStatics | ForeignTypes;
/* where one was let through until rustc looked at them all */
inline constexpr uint64_t Loose = Arms | Fields | MacroCalls | Macros;
} // namespace rust::place

#endif
