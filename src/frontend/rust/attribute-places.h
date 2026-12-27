#ifndef VROOM_FRONTEND_RUST_ATTRIBUTE_PLACES_H
#define VROOM_FRONTEND_RUST_ATTRIBUTE_PLACES_H
/*
 * attribute-places.h: what an attribute may be on.
 */
#include <stdint.h>

namespace rust
{

/* what an attribute is on, one bit each */
namespace place
{
constexpr uint64_t bit(uint32_t n)
{
    return uint64_t{1} << n;
}
constexpr uint64_t Crate = bit(0);
constexpr uint64_t Modules = bit(1);
constexpr uint64_t Crates = bit(2);
constexpr uint64_t Uses = bit(3);
constexpr uint64_t Statics = bit(4);
constexpr uint64_t Constants = bit(5);
constexpr uint64_t Functions = bit(6);
constexpr uint64_t ForeignModules = bit(7);
constexpr uint64_t Aliases = bit(8);
constexpr uint64_t Enums = bit(9);
constexpr uint64_t Structs = bit(10);
constexpr uint64_t Unions = bit(11);
constexpr uint64_t Traits = bit(12);
constexpr uint64_t TraitAliases = bit(13);
constexpr uint64_t InherentImpls = bit(14);
constexpr uint64_t TraitImpls = bit(15);
constexpr uint64_t Macros = bit(16);
constexpr uint64_t MacroCalls = bit(17);
constexpr uint64_t Variants = bit(18);
constexpr uint64_t Fields = bit(19);
constexpr uint64_t RequiredMethods = bit(20);
constexpr uint64_t ProvidedMethods = bit(21);
constexpr uint64_t AssociatedTypes = bit(22);
constexpr uint64_t AssociatedConstants = bit(23);
constexpr uint64_t InherentMethods = bit(24);
constexpr uint64_t ImplMethods = bit(25);
constexpr uint64_t ForeignFunctions = bit(26);
constexpr uint64_t ForeignStatics = bit(27);
constexpr uint64_t ForeignTypes = bit(28);
constexpr uint64_t Parameters = bit(29);
constexpr uint64_t TypeParameters = bit(30);
constexpr uint64_t LifetimeParameters = bit(31);
constexpr uint64_t ConstantParameters = bit(32);
constexpr uint64_t Predicates = bit(33);
constexpr uint64_t Statements = bit(34);
constexpr uint64_t Expressions = bit(35);
constexpr uint64_t Closures = bit(36);
constexpr uint64_t Arms = bit(37);
constexpr uint64_t PatternFields = bit(38);
constexpr uint64_t Everything = bit(39) - 1;
/* an impl's own, which are told apart only here */
constexpr uint64_t ImplConstants = AssociatedConstants;
constexpr uint64_t ImplTypes = AssociatedTypes;

constexpr uint64_t Bodies =
    Functions | InherentMethods | ImplMethods | ProvidedMethods;
constexpr uint64_t Methods = Bodies | RequiredMethods;
constexpr uint64_t Types = Structs | Enums | Unions;
constexpr uint64_t ForeignItems =
    ForeignFunctions | ForeignStatics | ForeignTypes;
/* where one was let through until rustc looked at them all */
constexpr uint64_t Loose = Arms | Fields | MacroCalls | Macros;
} // namespace place

} // namespace rust

#endif
