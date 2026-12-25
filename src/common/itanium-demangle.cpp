/*
 * itanium-demangle.cpp: a recursive descent over [abi:mangling]'s grammar
 * that builds text as it goes (itanium-demangle.h).
 *
 * A type is written around what it declares, so each one is two texts, what
 * is left and what is right of the declarator: "void (*" and ")(int)".  The
 * texts are in one arena of a fixed size; a name that outgrows it (one that
 * doubles by its substitutions) is given up.
 */
#include "common/itanium-demangle.h"

#include <array>
#include <string_view>
#include <stdint.h>

namespace common
{
namespace
{

using Text = std::string_view;

enum class Shape : uint8_t {
    Plain,
    Array,
    Function,
    LvalueReference,
    RvalueReference,
    Pack, /* an argument pack: `count` pieces from `first` on */
};

struct Piece {
    Text left, right;
    /* the last name in it, without its template arguments: what a
       constructor or destructor is called */
    Text base;
    /* a reference's: what it refers to is a function or an array */
    bool wrapped = false;
    Shape shape = Shape::Plain;
    uint16_t first = 0, count = 0;
};

struct Code {
    Text code, text;
};

constexpr std::array fundamental_types{
    Code{.code = "v", .text = "void"},
    Code{.code = "w", .text = "wchar_t"},
    Code{.code = "b", .text = "bool"},
    Code{.code = "c", .text = "char"},
    Code{.code = "a", .text = "signed char"},
    Code{.code = "h", .text = "unsigned char"},
    Code{.code = "s", .text = "short"},
    Code{.code = "t", .text = "unsigned short"},
    Code{.code = "i", .text = "int"},
    Code{.code = "j", .text = "unsigned int"},
    Code{.code = "l", .text = "long"},
    Code{.code = "m", .text = "unsigned long"},
    Code{.code = "x", .text = "long long"},
    Code{.code = "y", .text = "unsigned long long"},
    Code{.code = "n", .text = "__int128"},
    Code{.code = "o", .text = "unsigned __int128"},
    Code{.code = "f", .text = "float"},
    Code{.code = "d", .text = "double"},
    Code{.code = "e", .text = "long double"},
    Code{.code = "g", .text = "__float128"},
    Code{.code = "z", .text = "..."},
    Code{.code = "Di", .text = "char32_t"},
    Code{.code = "Ds", .text = "char16_t"},
    Code{.code = "Du", .text = "char8_t"},
    Code{.code = "Dn", .text = "std::nullptr_t"},
    Code{.code = "Da", .text = "auto"},
    Code{.code = "Dc", .text = "decltype(auto)"},
    Code{.code = "DF16_", .text = "_Float16"},
    Code{.code = "DF16b", .text = "std::bfloat16_t"},
};

/* [abi:mangling-literal]: how a literal of the type is written */
constexpr std::array literal_suffixes{
    Code{.code = "i", .text = ""},   Code{.code = "j", .text = "u"},
    Code{.code = "l", .text = "l"},  Code{.code = "m", .text = "ul"},
    Code{.code = "x", .text = "ll"}, Code{.code = "y", .text = "ull"},
};

constexpr std::array operators{
    Code{.code = "nw", .text = " new"},
    Code{.code = "na", .text = " new[]"},
    Code{.code = "dl", .text = " delete"},
    Code{.code = "da", .text = " delete[]"},
    Code{.code = "aw", .text = " co_await"},
    Code{.code = "ps", .text = "+"},
    Code{.code = "ng", .text = "-"},
    Code{.code = "ad", .text = "&"},
    Code{.code = "de", .text = "*"},
    Code{.code = "co", .text = "~"},
    Code{.code = "pl", .text = "+"},
    Code{.code = "mi", .text = "-"},
    Code{.code = "ml", .text = "*"},
    Code{.code = "dv", .text = "/"},
    Code{.code = "rm", .text = "%"},
    Code{.code = "an", .text = "&"},
    Code{.code = "or", .text = "|"},
    Code{.code = "eo", .text = "^"},
    Code{.code = "aS", .text = "="},
    Code{.code = "pL", .text = "+="},
    Code{.code = "mI", .text = "-="},
    Code{.code = "mL", .text = "*="},
    Code{.code = "dV", .text = "/="},
    Code{.code = "rM", .text = "%="},
    Code{.code = "aN", .text = "&="},
    Code{.code = "oR", .text = "|="},
    Code{.code = "eO", .text = "^="},
    Code{.code = "ls", .text = "<<"},
    Code{.code = "rs", .text = ">>"},
    Code{.code = "lS", .text = "<<="},
    Code{.code = "rS", .text = ">>="},
    Code{.code = "eq", .text = "=="},
    Code{.code = "ne", .text = "!="},
    Code{.code = "lt", .text = "<"},
    Code{.code = "gt", .text = ">"},
    Code{.code = "le", .text = "<="},
    Code{.code = "ge", .text = ">="},
    Code{.code = "ss", .text = "<=>"},
    Code{.code = "nt", .text = "!"},
    Code{.code = "aa", .text = "&&"},
    Code{.code = "oo", .text = "||"},
    Code{.code = "pp", .text = "++"},
    Code{.code = "mm", .text = "--"},
    Code{.code = "cm", .text = ","},
    Code{.code = "pm", .text = "->*"},
    Code{.code = "pt", .text = "->"},
    Code{.code = "cl", .text = "()"},
    Code{.code = "ix", .text = "[]"},
    Code{.code = "qu", .text = "?"},
};

/* [abi:mangling-special]: what a symbol that is no entity's own is for */
constexpr std::array special_types{
    Code{.code = "TV", .text = "vtable for "},
    Code{.code = "TT", .text = "VTT for "},
    Code{.code = "TI", .text = "typeinfo for "},
    Code{.code = "TS", .text = "typeinfo name for "},
};
constexpr std::array special_names{
    Code{.code = "TW", .text = "thread-local wrapper routine for "},
    Code{.code = "TH", .text = "thread-local initialization routine for "},
    Code{.code = "GV", .text = "guard variable for "},
};

class Demangler
{
  public:
    /* <mangled-name> ::= _Z <encoding> [. <vendor-specific suffix>]; empty
       when it is not one */
    Text run(Text mangled);

  private:
    static constexpr size_t arena_size = 1U << 16;
    static constexpr uint32_t depth_limit = 128;

    /* what the name of a function says of the rest of its encoding */
    struct NameState {
        bool no_return_type = false; /* a constructor, destructor, conversion */
        bool ends_with_arguments = false;
        Text qualifiers; /* a member function's cv- and ref-qualifiers */
    };

    Text fail()
    {
        failed = true;
        rest = {};
        return {};
    }
    bool take(Text prefix)
    {
        if (!rest.starts_with(prefix))
            return false;
        rest.remove_prefix(prefix.size());
        return true;
    }
    char next() const
    {
        if (rest.empty())
            return 0;
        return rest.front();
    }
    void expect(Text prefix)
    {
        if (!take(prefix))
            fail();
    }
    /* the texts of `parts`, one after the other */
    template <class... Parts> Text join(Parts... parts)
    {
        size_t begins = used;
        (put(parts), ...);
        return {arena.data() + begins, used - begins};
    }
    void put(Text part)
    {
        if (part.size() > arena_size - used) {
            fail();
            return;
        }
        for (char c : part)
            arena[used++] = c;
    }
    template <size_t N> Text one_of(const std::array<Code, N> &table)
    {
        for (const Code &each : table)
            if (take(each.code))
                return each.text;
        return {};
    }
    static Piece named(Text text, Text base)
    {
        return {.left = text, .right = {}, .base = base};
    }
    Text whole(const Piece &piece)
    {
        if (piece.shape == Shape::Pack) {
            Text all;
            for (uint32_t i = 0; i < piece.count; i++)
                all = listed(all, packed[piece.first + i]);
            return all;
        }
        if (piece.right.empty())
            return piece.left;
        return join(piece.left, piece.right);
    }
    /* `all, piece`; an empty pack adds nothing */
    Text listed(Text all, const Piece &piece)
    {
        Text each = whole(piece);
        if (each.empty())
            return all;
        if (all.empty())
            return each;
        return join(all, Text(", "), each);
    }
    void substitutable(const Piece &piece)
    {
        if (known == substitutions.size())
            fail();
        else
            substitutions[known++] = piece;
    }
    /* `count` pieces of a pack, to be filled in */
    Piece pack_of(uint32_t count)
    {
        if (count > packed.size() - packed_count) {
            fail();
            count = 0;
        }
        Piece pack{.shape = Shape::Pack,
                   .first = static_cast<uint16_t>(packed_count),
                   .count = static_cast<uint16_t>(count)};
        packed_count += count;
        return pack;
    }

    uint64_t number();
    uint32_t sequence();
    Text cv_qualifiers();
    Text encoding();
    Text special_name();
    void call_offset();
    Text parameters();
    Text literal();
    Piece name(NameState &state, bool of_encoding);
    Piece nested_name(NameState &state, bool of_encoding);
    Piece local_name(NameState &state);
    Piece unqualified_name(NameState &state, Text scope);
    Piece source_name();
    Piece within(const Piece &prefix, NameState &state);
    Piece with_arguments(const Piece &prefix, bool of_encoding);
    Piece substitution();
    Piece template_parameter();
    Piece template_argument();
    Piece type();
    Piece function_type(Text qualifiers);
    Piece array_type();
    Piece qualified(const Piece &of, Text qualifiers);
    Piece pointer(const Piece &to, Text sign, Shape shape);

    Text rest;
    bool failed = false;
    /* no template parameter is known: the arguments follow */
    bool ahead = false;
    /* a template parameter is a generic lambda's auto */
    bool lambda = false;
    uint32_t depth = 0;
    uint32_t known = 0, packed_count = 0, argument_count = 0;
    size_t used = 0;
    std::array<Piece, 256> substitutions;
    std::array<Piece, 512> packed;
    /* what T_, T0_, ... are */
    std::array<Piece, 64> arguments;
    std::array<char, arena_size> arena;
};

uint64_t Demangler::number()
{
    if (next() < '0' || next() > '9') {
        fail();
        return 0;
    }
    uint64_t made = 0;
    while (next() >= '0' && next() <= '9') {
        made = made * 10 + static_cast<uint64_t>(next() - '0');
        rest.remove_prefix(1);
        if (made > UINT32_MAX) {
            fail();
            return 0;
        }
    }
    return made;
}

/* <seq-id> in base 36, up to its _: 0 for none, else its value + 1 */
uint32_t Demangler::sequence()
{
    if (take("_"))
        return 0;
    uint64_t made = 0;
    while (!take("_")) {
        char c = next();
        if (c >= '0' && c <= '9')
            made = made * 36 + static_cast<uint64_t>(c - '0');
        else if (c >= 'A' && c <= 'Z')
            made = made * 36 + static_cast<uint64_t>(c - 'A') + 10;
        else
            fail();
        if (failed || made >= UINT16_MAX) {
            fail();
            return 0;
        }
        rest.remove_prefix(1);
    }
    return static_cast<uint32_t>(made) + 1;
}

/* <CV-qualifiers> ::= [r] [V] [K] */
Text Demangler::cv_qualifiers()
{
    bool restricted = take("r");
    Text made;
    if (take("V"))
        made = " volatile";
    if (take("K"))
        made = join(Text(" const"), made);
    if (restricted)
        made = join(made, Text(" restrict"));
    return made;
}

/* <source-name> ::= <number> <identifier> */
Piece Demangler::source_name()
{
    uint64_t length = number();
    if (failed || !length || length > rest.size()) {
        fail();
        return {};
    }
    Text identifier = rest.substr(0, length);
    rest.remove_prefix(length);
    if (identifier.starts_with("_GLOBAL__N"))
        identifier = "(anonymous namespace)";
    return named(identifier, identifier);
}

/* <unqualified-name>: `scope` is the name of the class of a constructor or a
   destructor */
Piece Demangler::unqualified_name(NameState &state, Text scope)
{
    Piece made;
    state.no_return_type = false;
    (void)take("L"); /* (of internal linkage) */
    char c = next();
    if (c >= '0' && c <= '9') {
        made = source_name();
    } else if (take("CI")) {
        /* (an inheriting one: the base class it is inherited from) */
        (void)number();
        (void)type();
        made = named(scope, scope);
        state.no_return_type = true;
    } else if (c == 'C' || (c == 'D' && rest.size() > 1 && rest[1] >= '0' &&
                            rest[1] <= '9')) {
        rest.remove_prefix(1);
        (void)number();
        if (scope.empty())
            fail();
        if (c == 'D')
            scope = join(Text("~"), scope);
        made = named(scope, scope);
        state.no_return_type = true;
    } else if (take("DC")) {
        /* (a structured binding declaration) */
        Text names = source_name().left;
        while (!failed && !take("E"))
            names = join(names, Text(", "), source_name().left);
        names = join(Text("["), names, Text("]"));
        made = named(names, names);
    } else if (take("Ut")) {
        Text count;
        if (!take("_")) {
            Text digits = rest;
            (void)number();
            count = digits.substr(0, digits.size() - rest.size());
            expect("_");
        }
        Text unnamed = join(Text("'unnamed"), count, Text("'"));
        made = named(unnamed, unnamed);
    } else if (take("Ul")) {
        bool outer = lambda;
        lambda = true;
        Text taken = parameters();
        lambda = outer;
        expect("E");
        Text count;
        if (!take("_")) {
            Text digits = rest;
            (void)number();
            count = digits.substr(0, digits.size() - rest.size());
            expect("_");
        }
        Text closure =
            join(Text("'lambda"), count, Text("'("), taken, Text(")"));
        made = named(closure, closure);
    } else if (take("cv")) {
        bool outer = ahead;
        ahead = true;
        Text to = whole(type());
        ahead = outer;
        Text conversion = join(Text("operator "), to);
        made = named(conversion, conversion);
        state.no_return_type = true;
    } else if (take("li")) {
        Text literal = join(Text("operator\"\" "), source_name().left);
        made = named(literal, literal);
    } else {
        Text spelled = one_of(operators);
        if (spelled.empty())
            fail();
        spelled = join(Text("operator"), spelled);
        made = named(spelled, spelled);
    }
    while (take("B"))
        made.left =
            join(made.left, Text("[abi:"), source_name().left, Text("]"));
    return made;
}

/* prefix::name, of each element of a pack */
Piece Demangler::within(const Piece &prefix, NameState &state)
{
    if (prefix.shape != Shape::Pack) {
        Piece made = unqualified_name(state, prefix.base);
        if (!prefix.left.empty())
            made.left = join(whole(prefix), Text("::"), made.left);
        return made;
    }
    Piece pack = pack_of(prefix.count);
    Piece last = unqualified_name(state, {});
    for (uint32_t i = 0; i < pack.count; i++)
        packed[pack.first + i] =
            named(join(whole(packed[prefix.first + i]), Text("::"), last.left),
                  last.base);
    return pack;
}

/* <template-arg> ::= <type> | <expr-primary> | X <expression> E, but for a
   pack; an expression is a template parameter, a literal or an entity's
   address here */
Piece Demangler::template_argument()
{
    bool expression = take("X");
    Piece made;
    if (expression && take("ad")) {
        Text address = join(Text("&"), literal());
        made = named(address, address);
    } else if (next() == 'L') {
        Text value = literal();
        made = named(value, value);
    } else if (expression) {
        made = template_parameter();
    } else {
        made = type();
    }
    if (expression)
        expect("E");
    return made;
}

/* `prefix` with the <template-args> ::= I <template-arg>* E that follow;
   where they hold a parameter pack that nothing expands, a pack of the names */
Piece Demangler::with_arguments(const Piece &prefix, bool of_encoding)
{
    expect("I");
    std::array<Piece, 64> read;
    uint32_t count = 0;
    uint32_t expanded = 0;
    bool unexpanded = false;
    while (!failed && !take("E")) {
        Piece argument;
        bool whole_pack = false;
        /* <template-param-decl> <template-arg>: what the parameter is, where
           the argument alone does not say */
        if (take("Tk")) {
            NameState constraint;
            (void)name(constraint, false);
        } else if (take("Tn")) {
            (void)type();
        } else {
            (void)take("Ty");
        }
        if (take("J")) {
            whole_pack = true;
            std::array<Piece, 64> elements;
            uint32_t given = 0;
            while (!failed && !take("E")) {
                if (given == elements.size())
                    fail();
                else
                    elements[given++] = template_argument();
            }
            argument = pack_of(given);
            for (uint32_t i = 0; i < argument.count; i++)
                packed[argument.first + i] = elements[i];
        } else {
            whole_pack = rest.starts_with("Dp");
            argument = template_argument();
        }
        if (count == read.size()) {
            fail();
            break;
        }
        if (argument.shape == Shape::Pack && !whole_pack) {
            if (unexpanded && expanded != argument.count)
                fail();
            unexpanded = true;
            expanded = argument.count;
        }
        read[count++] = argument;
        /* (the ones after may name it) */
        if (of_encoding) {
            arguments[count - 1] = argument;
            argument_count = count;
        }
    }
    if (of_encoding)
        argument_count = count;
    if (failed)
        return {};
    uint32_t names = 1;
    Piece pack;
    if (prefix.shape == Shape::Pack) {
        unexpanded = true;
        expanded = prefix.count;
    }
    if (unexpanded) {
        names = expanded;
        pack = pack_of(names);
    }
    Piece made;
    for (uint32_t n = 0; n < names && !failed; n++) {
        Text all;
        for (uint32_t i = 0; i < count; i++) {
            Piece argument = read[i];
            /* (a J or Dp argument keeps its shape: its elements are all
               listed.  A pack else is one the names are a pack by) */
            if (argument.shape == Shape::Pack && unexpanded &&
                argument.count == expanded)
                argument = packed[argument.first + n];
            all = listed(all, argument);
        }
        Piece of = prefix;
        if (prefix.shape == Shape::Pack)
            of = packed[prefix.first + n];
        made = named(join(of.left, Text("<"), all, Text(">")), of.base);
        if (unexpanded)
            packed[pack.first + n] = made;
    }
    if (unexpanded)
        return pack;
    return made;
}

/* <substitution> ::= S_ | S <seq-id> _ and the abbreviations of std */
Piece Demangler::substitution()
{
    if (take("Sa"))
        return named("std::allocator", "allocator");
    if (take("Sb"))
        return named("std::basic_string", "basic_string");
    if (take("Ss"))
        return named("std::string", "string");
    if (take("Si"))
        return named("std::istream", "istream");
    if (take("So"))
        return named("std::ostream", "ostream");
    if (take("Sd"))
        return named("std::iostream", "iostream");
    expect("S");
    uint32_t which = sequence();
    if (which >= known) {
        fail();
        return {};
    }
    return substitutions[which];
}

/* <template-param> ::= T_ | T <number> _ */
Piece Demangler::template_parameter()
{
    expect("T");
    uint64_t which = 0;
    if (!take("_")) {
        which = number() + 1;
        expect("_");
    }
    if (lambda)
        return named("auto", {});
    if (ahead || which >= argument_count) {
        fail();
        return {};
    }
    return arguments[which];
}

/* <nested-name> ::= N [<CV-qualifiers>] [<ref-qualifier>] <prefix> <name> E */
Piece Demangler::nested_name(NameState &state, bool of_encoding)
{
    expect("N");
    Text qualifiers = cv_qualifiers();
    if (take("R"))
        qualifiers = join(qualifiers, Text(" &"));
    else if (take("O"))
        qualifiers = join(qualifiers, Text(" &&"));
    Piece prefix;
    bool pushed = false;
    if (take("St"))
        prefix = named("std", "std");
    while (!failed && !take("E")) {
        state.ends_with_arguments = false;
        pushed = true;
        if (next() == 'I') {
            if (prefix.left.empty() && prefix.shape != Shape::Pack)
                fail();
            prefix = with_arguments(prefix, of_encoding);
            state.ends_with_arguments = true;
        } else if (next() == 'S') {
            prefix = substitution();
            pushed = false;
            continue;
        } else if (next() == 'T') {
            prefix = template_parameter();
        } else {
            /* (a constructor of std::string is basic_string's) */
            char c = next();
            if (prefix.left == "std::string" && (c == 'C' || c == 'D'))
                prefix = named("std::basic_string<char, std::char_traits<char>"
                               ", std::allocator<char>>",
                               "basic_string");
            prefix = within(prefix, state);
        }
        if (next() == 'M') /* (a data member's initializer) */
            rest.remove_prefix(1);
        substitutable(prefix);
    }
    /* (the whole name is a type's to add, and no function's) */
    if (pushed && known)
        known--;
    state.qualifiers = qualifiers;
    return prefix;
}

/* <local-name> ::= Z <function encoding> E <entity name> [<discriminator>]
                ::= Z <function encoding> E s [<discriminator>] */
Piece Demangler::local_name(NameState &state)
{
    expect("Z");
    std::array<Piece, 64> outer = arguments;
    uint32_t outer_count = argument_count;
    Text function = encoding();
    expect("E");
    Piece made;
    if (take("s"))
        made = named("string literal", {});
    else if (next() == 'd')
        fail(); /* (in a default argument) */
    else
        made = name(state, true);
    if (!state.ends_with_arguments) {
        arguments = outer;
        argument_count = outer_count;
    }
    /* <discriminator> ::= _ <digit> | __ <number> _ */
    if (take("__")) {
        (void)number();
        expect("_");
    } else if (next() == '_' && rest.size() > 1 && rest[1] >= '0' &&
               rest[1] <= '9') {
        rest.remove_prefix(2);
    }
    made.left = join(function, Text("::"), made.left);
    return made;
}

/* <name>, of an encoding or a type */
Piece Demangler::name(NameState &state, bool of_encoding)
{
    state = {};
    if (next() == 'N')
        return nested_name(state, of_encoding);
    if (next() == 'Z')
        return local_name(state);
    Piece made;
    bool substituted = false;
    if (take("St")) {
        made = unqualified_name(state, {});
        made.left = join(Text("std::"), made.left);
    } else if (next() == 'S') {
        made = substitution();
        substituted = true;
    } else {
        made = unqualified_name(state, {});
    }
    if (next() == 'I') {
        if (!substituted)
            substitutable(made);
        made = with_arguments(made, of_encoding);
        state.ends_with_arguments = true;
    }
    return made;
}

/* <expr-primary> ::= L <type> <value> E */
Text Demangler::literal()
{
    expect("L");
    if (take("_Z")) {
        Text entity = encoding();
        expect("E");
        return entity;
    }
    if (take("b0E"))
        return "false";
    if (take("b1E"))
        return "true";
    if (take("DnE") || take("Dn0E"))
        return "nullptr";
    Text suffix;
    Text cast;
    bool plain = false;
    for (const Code &each : literal_suffixes)
        if (!plain && take(each.code)) {
            plain = true;
            suffix = each.text;
        }
    if (!plain) {
        /* (a floating value's bits are not written out here) */
        if (Text("fdeg").contains(next()))
            return fail();
        cast = join(Text("("), whole(type()), Text(")"));
    }
    Text sign;
    if (take("n"))
        sign = "-";
    size_t digits = 0;
    while (digits < rest.size() && rest[digits] >= '0' && rest[digits] <= '9')
        digits++;
    if (!digits)
        return fail();
    Text value = rest.substr(0, digits);
    rest.remove_prefix(digits);
    expect("E");
    return join(cast, sign, value, suffix);
}

Piece Demangler::qualified(const Piece &of, Text qualifiers)
{
    Piece made = of;
    if (of.shape == Shape::Pack) {
        made = pack_of(of.count);
        for (uint32_t i = 0; i < made.count; i++)
            packed[made.first + i] =
                qualified(packed[of.first + i], qualifiers);
        return made;
    }
    if (of.shape == Shape::Function)
        made.right = join(of.right, qualifiers);
    else
        made.left = join(of.left, qualifiers);
    return made;
}

/* `to` with a *, & or && ([dcl.ref]/6: an & to a reference is an &) */
Piece Demangler::pointer(const Piece &to, Text sign, Shape shape)
{
    Piece made = to;
    if (to.shape == Shape::Pack) {
        made = pack_of(to.count);
        for (uint32_t i = 0; i < made.count; i++)
            packed[made.first + i] = pointer(packed[to.first + i], sign, shape);
        return made;
    }
    bool referred = to.shape == Shape::LvalueReference ||
                    to.shape == Shape::RvalueReference;
    if (referred && shape != Shape::Plain) {
        if (shape == Shape::LvalueReference &&
            to.shape == Shape::RvalueReference) {
            made.left = to.left.substr(0, to.left.size() - 1);
            made.shape = shape;
        }
        return made;
    }
    made.base = {};
    made.shape = shape;
    if (to.shape == Shape::Function || to.shape == Shape::Array) {
        Text opening = "(";
        if (to.shape == Shape::Array)
            opening = " (";
        made.left = join(to.left, opening, sign);
        made.right = join(Text(")"), to.right);
    } else {
        made.left = join(to.left, sign);
    }
    return made;
}

/* <function-type> ::= [<exception-spec>] F [Y] <return type> <parameters>
   [<ref-qualifier>] E */
Piece Demangler::function_type(Text qualifiers)
{
    Text exceptions;
    if (take("Do"))
        exceptions = " noexcept";
    expect("F");
    (void)take("Y");
    Piece returned = type();
    Text taken = parameters();
    if (take("R"))
        qualifiers = join(qualifiers, Text(" &"));
    else if (take("O"))
        qualifiers = join(qualifiers, Text(" &&"));
    expect("E");
    return {.left = join(returned.left, Text(" ")),
            .right = join(Text("("), taken, Text(")"), returned.right,
                          qualifiers, exceptions),
            .base = {},
            .shape = Shape::Function};
}

/* <array-type> ::= A [<number> | <expression>] _ <element type>; the expression
   is a template parameter here */
Piece Demangler::array_type()
{
    expect("A");
    Text bound;
    if (next() == 'T') {
        bound = whole(template_parameter());
    } else if (next() != '_') {
        Text digits = rest;
        (void)number();
        bound = digits.substr(0, digits.size() - rest.size());
    }
    expect("_");
    Piece element = type();
    Text inner = element.right;
    if (inner.starts_with(" ["))
        inner.remove_prefix(1);
    return {.left = element.left,
            .right = join(Text(" ["), bound, Text("]"), inner),
            .base = {},
            .shape = Shape::Array};
}

Piece Demangler::type()
{
    if (failed || depth == depth_limit) {
        fail();
        return {};
    }
    depth++;
    Piece made;
    bool counts = true; /* (as a substitution) */
    Text rest_before = rest;
    char c = next();
    if (c == 'r' || c == 'V' || c == 'K') {
        Text qualifiers = cv_qualifiers();
        if (next() == 'F' || rest.starts_with("Do"))
            made = function_type(qualifiers);
        else
            made = qualified(type(), qualifiers);
    } else if (take("P")) {
        made = pointer(type(), "*", Shape::Plain);
    } else if (take("R")) {
        made = pointer(type(), "&", Shape::LvalueReference);
    } else if (take("O")) {
        made = pointer(type(), "&&", Shape::RvalueReference);
    } else if (take("Dp")) {
        /* (the elements of what it expands) */
        made = type();
        if (lambda)
            made.right = join(made.right, Text("..."));
        else if (made.shape != Shape::Pack)
            fail();
    } else if (c == 'F' || rest.starts_with("Do")) {
        made = function_type({});
    } else if (c == 'A') {
        made = array_type();
    } else if (take("M")) {
        Text of = whole(type());
        Piece member = type();
        if (member.shape != Shape::Function && member.shape != Shape::Array)
            of = join(Text(" "), of);
        made = pointer(member, join(of, Text("::*")), Shape::Plain);
    } else if (take("Dv")) {
        uint64_t before = rest.size();
        Text digits = rest;
        (void)number();
        Text lanes = digits.substr(0, before - rest.size());
        expect("_");
        Text element = whole(type());
        made.left = join(element, Text(" vector["), lanes, Text("]"));
    } else if (take("DB") || take("DU")) {
        Text digits = rest;
        (void)number();
        Text width = digits.substr(0, digits.size() - rest.size());
        expect("_");
        Text sign;
        if (rest_before[1] == 'U')
            sign = "unsigned ";
        made.left = join(sign, Text("_BitInt("), width, Text(")"));
        counts = false;
    } else if (take("u")) {
        made = source_name();
    } else if (c == 'T' && !(rest.starts_with("Ts") || rest.starts_with("Tu") ||
                             rest.starts_with("Te"))) {
        made = template_parameter();
        /* <template-template-param> <template-args> */
        if (next() == 'I' && !failed) {
            substitutable(made);
            made = with_arguments(made, false);
        }
    } else if (c == 'S' && !rest.starts_with("St")) {
        NameState state;
        made = name(state, false);
        counts = state.ends_with_arguments;
    } else if (Text spelled = one_of(fundamental_types); !spelled.empty()) {
        made.left = spelled;
        counts = false;
    } else {
        /* <class-enum-type> ::= <name> | Ts <name> | Tu <name> | Te <name> */
        if (c == 'T')
            rest.remove_prefix(2);
        else if (c == 'D' || c == 'U' || c == 'C')
            fail();
        NameState state;
        if (!failed)
            made = name(state, false);
    }
    if (counts)
        substitutable(made);
    depth--;
    return made;
}

/* <type>+, one void for none, up to what cannot begin a type */
Text Demangler::parameters()
{
    if (next() == 'v') {
        rest.remove_prefix(1);
        return {};
    }
    Text all;
    while (!failed && !rest.empty() && next() != 'E' && next() != '.') {
        if ((next() == 'R' || next() == 'O') && rest.size() > 1 &&
            rest[1] == 'E')
            break; /* (a function type's ref-qualifier) */
        all = listed(all, type());
    }
    return all;
}

/* <call-offset> ::= h <nv-offset> _ | v <offset> _ <vcall offset> _ */
void Demangler::call_offset()
{
    uint32_t numbers = 1;
    if (take("v"))
        numbers = 2;
    else
        expect("h");
    for (uint32_t i = 0; i < numbers; i++) {
        (void)take("n");
        (void)number();
        expect("_");
    }
}

Text Demangler::special_name()
{
    if (Text of = one_of(special_types); !of.empty())
        return join(of, whole(type()));
    if (Text of = one_of(special_names); !of.empty()) {
        NameState state;
        return join(of, whole(name(state, true)));
    }
    if (take("Tc")) {
        call_offset();
        call_offset();
        return join(Text("covariant return thunk to "), encoding());
    }
    if (take("TC")) {
        Text base = whole(type());
        (void)number();
        expect("_");
        return join(Text("construction vtable for "), base, Text("-in-"),
                    whole(type()));
    }
    if (take("GR")) {
        NameState state;
        Text of = whole(name(state, true));
        (void)sequence();
        return join(Text("reference temporary for "), of);
    }
    if (rest.starts_with("Th") || rest.starts_with("Tv")) {
        Text kind = "virtual thunk to ";
        if (rest[1] == 'h')
            kind = "non-virtual thunk to ";
        rest.remove_prefix(1);
        call_offset();
        return join(kind, encoding());
    }
    return fail();
}

/* <encoding> ::= <function name> <bare-function-type> | <data name> |
   <special-name> */
Text Demangler::encoding()
{
    if (failed || depth == depth_limit)
        return fail();
    if (next() == 'G' || next() == 'T')
        return special_name();
    depth++;
    NameState state;
    Piece of = name(state, true);
    Text made = of.left;
    if (!failed && !rest.empty() && next() != 'E' && next() != '.') {
        /* [abi:mangling]: "non-template function names do not have return
           types encoded", a template's do, but for a constructor's, a
           destructor's and a conversion's */
        Piece returned;
        if (state.ends_with_arguments && !state.no_return_type) {
            returned = type();
            if (returned.right.empty())
                returned.left = join(returned.left, Text(" "));
        }
        Text taken = parameters();
        made = join(returned.left, made, Text("("), taken, Text(")"),
                    returned.right, state.qualifiers);
    }
    depth--;
    return made;
}

Text Demangler::run(Text mangled)
{
    rest = mangled;
    failed = ahead = lambda = false;
    depth = known = packed_count = argument_count = 0;
    used = 0;
    if (!take("_Z"))
        return {};
    Text made = encoding();
    if (next() == '.') {
        made = join(made, Text(" ("), rest, Text(")"));
        rest = {};
    }
    if (failed || !rest.empty())
        return {};
    return made;
}

} // namespace

struct ItaniumDemangler {
    Demangler state;
};

ItaniumDemangler *itanium_demangler_new()
{
    /* (run() sets what a name starts from) */
    void *room = calloc(1, sizeof(ItaniumDemangler));
    if (!room)
        out_of_memory();
    return static_cast<ItaniumDemangler *>(room);
}

void itanium_demangler_free(ItaniumDemangler *demangler)
{
    free(demangler);
}

bool itanium_demangle(ItaniumDemangler *demangler, const char *symbol,
                      Buffer *out)
{
    Text made = demangler->state.run(symbol);
    if (made.empty())
        return false;
    buffer_append(out, made.data(), made.size());
    return true;
}

} // namespace common
