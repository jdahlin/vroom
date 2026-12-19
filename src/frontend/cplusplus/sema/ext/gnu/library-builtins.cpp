/*
 * library-builtins.cpp: [ext:gnu_library_builtins] GCC's __builtin_ forms
 * of ISO C library functions (GCC manual 6.63, Other Built-in Functions
 * Provided by GCC: "GCC includes built-in versions of many of the
 * functions in the standard C library.  These functions come in two
 * forms: one whose names start with the __builtin_ prefix, and the other
 * without.  Both forms have the same type (including prototype), the same
 * address (when their address is taken), and the same meaning as the C
 * library functions").  clang declares one implicitly at its first use,
 * with its C library prototype, and calls the library function where it
 * does not expand it; so does analysis: an unqualified name lookup finds
 * nothing for __builtin_NAME, NAME in the table below, and the function
 * is declared in the global namespace with C language linkage ([dcl.link])
 * under the library's name, which is its symbol.
 */
#include "common/int128.h"
#include <algorithm>
#include <bit>
#include <array>
#include "../../../cplusplus-internal.h"
#include "frontend/cplusplus/c-headers.h"
#include "frontend/cplusplus/c-builtin-fold.h"
#include "frontend/cplusplus/c-front-end.h"
#include "frontend/cplusplus/builtin-registry.h"
#include "frontend/cplusplus/sema.h"
#include "frontend/cplusplus/sema/class.h"
#include "frontend/cplusplus/sema/enum.h"
#include <limits>

namespace cplusplus
{

/* a pointer to a fundamental type with the cv-qualifiers on the pointee */
QualifiedType SemanticAnalysis::builtin_pointer(FundamentalType f,
                                                Qualifiers pointee_cv)
{
    QualifiedType q =
        QualifiedType::make(type_table.fundamental(f), pointee_cv);
    return QualifiedType::make(type_table.pointer_to(q), cv_none);
}

QualifiedType SemanticAnalysis::builtin_scalar(FundamentalType f)
{
    return QualifiedType::make(type_table.fundamental(f), cv_none);
}

/* the unsigned integer type of the signed one f */
static FundamentalType unsigned_integer(FundamentalType f)
{
    switch (f) {
    case FundamentalType::Int:
        return FundamentalType::UnsignedInt;
    case FundamentalType::LongInt:
        return FundamentalType::UnsignedLongInt;
    case FundamentalType::LongLongInt:
        return FundamentalType::UnsignedLongLongInt;
    default:
        return FundamentalType::UnsignedInt128;
    }
}

/*
 * One type of a library builtin's prototype at *p, in Builtins.def's
 * encoding (clang's Builtins.td; frontend/c/libbuiltins.inc, which
 * gen-libbuiltins.py makes from it): the prefixes L (long), S (signed),
 * U (unsigned), I (a required constant), X (complex); the type letters v b
 * c s i f d, z (size_t), Y (ptrdiff_t), w (wchar_t), P (FILE, as void), W
 * (int64_t), Z (int32_t); the suffixes * (pointer), C, D (const, volatile)
 * and R (restrict, no meaning here).  False for a type this front end has
 * no type for (__float128, __int128 pointers are read).
 */
bool SemanticAnalysis::library_type(const char *&p, QualifiedType &t)
{
    int longs = 0;
    bool is_signed = false, is_unsigned = false, complex = false;
    for (;; p++) {
        if (*p == 'L')
            longs++;
        else if (*p == 'S')
            is_signed = true;
        else if (*p == 'U')
            is_unsigned = true;
        else if (*p == 'X')
            complex = true;
        else if (*p != 'I')
            break;
    }
    FundamentalType f = FundamentalType::None;
    switch (*p++) {
    case 'v':
        f = FundamentalType::Void;
        break;
    case 'b':
        f = FundamentalType::Bool;
        break;
    case 'c':
        f = FundamentalType::Char;
        if (is_unsigned)
            f = FundamentalType::UnsignedChar;
        else if (is_signed)
            f = FundamentalType::SignedChar;
        break;
    case 's':
        f = FundamentalType::ShortInt;
        if (is_unsigned)
            f = FundamentalType::UnsignedShortInt;
        break;
    case 'i':
        if (longs == 0)
            f = FundamentalType::Int;
        else if (longs == 1)
            f = FundamentalType::LongInt;
        else if (longs == 2)
            f = FundamentalType::LongLongInt;
        else
            f = FundamentalType::Int128;
        if (is_unsigned)
            f = unsigned_integer(f);
        longs = 0;
        break;
    case 'f':
        f = FundamentalType::Float;
        break;
    case 'd':
        if (longs > 1)
            return false;
        f = FundamentalType::Double;
        if (longs)
            f = FundamentalType::LongDouble;
        longs = 0;
        break;
    case 'z':
        /* [support.types.layout]/3: "The type size_t is an
           implementation-defined unsigned integer type", sizeof's */
        f = size_fundamental_type();
        break;
    case 'Y':
        f = ptrdiff_fundamental_type();
        break;
    case 'w':
        f = FundamentalType::WcharT;
        break;
    case 'P':
        f = FundamentalType::Void;
        break;
    case 'W':
        f = FundamentalType::LongInt;
        break;
    case 'Z':
        f = FundamentalType::Int;
        break;
    default:
        return false;
    }
    if (longs)
        return false;
    t = builtin_scalar(f);
    if (complex)
        t = QualifiedType::make(type_table.complex_of(t), cv_none);
    for (;; p++) {
        if (*p == '*') {
            t = QualifiedType::make(type_table.pointer_to(t), cv_none);
            /* (an address space) */
            while (p[1] >= '0' && p[1] <= '9')
                p++;
        } else if (*p == 'C' || *p == 'D') {
            Qualifiers cv = cv_volatile;
            if (*p == 'C')
                cv = cv_const;
            t = QualifiedType::make(t.unqualified(), t.cv() | cv);
        } else if (*p != 'R') {
            break;
        }
    }
    return true;
}

/* the function name names, declared at its first use with C language
   linkage and the GNU flags given */
sema::Function SemanticAnalysis::declare_builtin(
    uint32_t name, uint32_t symbol, QualifiedType result,
    CheckedSpan<const QualifiedType> parameters, bool variadic, GnuFlags flags,
    bool non_throwing)
{
    const sema::FunctionDeclaration e = new_function(symbol, global_scope());
    e.declare_type(QualifiedType::make(
        type_table.function(result, parameters, variadic, non_throwing),
        cv_none));
    e.declare_linkage(Entity::Linkage::External);
    entity_table.give_c_linkage(e);
    entity_table[e].gnu_flags = flags;
    entity_table.bind(0, name, e);
    return function_of(e);
}

/* the scalar letters of the C front end's builtin signatures and their
   types */
static constexpr char signature_letters[] = "vbcChiulLwWzfdDFBHIQENUGxg";
static constexpr FundamentalType signature_types[] = {
    FundamentalType::Void,
    FundamentalType::Bool,
    FundamentalType::Char,
    FundamentalType::UnsignedChar,
    FundamentalType::UnsignedShortInt,
    FundamentalType::Int,
    FundamentalType::UnsignedInt,
    FundamentalType::LongInt,
    FundamentalType::UnsignedLongInt,
    FundamentalType::LongLongInt,
    FundamentalType::UnsignedLongLongInt,
    FundamentalType::UnsignedLongInt,
    FundamentalType::Float,
    FundamentalType::Double,
    FundamentalType::LongDouble,
    /* F, B and H: the x86 builtins' vectors of 16 bytes (v4sf, v16qi, v8hi),
       made from these elements */
    FundamentalType::Float,
    FundamentalType::Char,
    FundamentalType::ShortInt,
    /* I, Q and E: vectors of 16 bytes of int, long long and double (v4si,
       v2di, v2df); N: short */
    FundamentalType::Int,
    FundamentalType::LongLongInt,
    FundamentalType::Double,
    FundamentalType::ShortInt,
    /* U and G: vectors of unsigned char and unsigned short */
    FundamentalType::UnsignedChar,
    FundamentalType::UnsignedShortInt,
    /* x and g: _Float16 and __bf16 */
    FundamentalType::Float16,
    FundamentalType::Bfloat16,
};

enum class FloatingBuiltin {
    None,
    Infinity,
    QuietNan,
    SignalingNan,
    InfinitySign,
    IsSignaling,
};

static FloatingBuiltin floating_builtin_kind(const char *spelling,
                                             size_t length)
{
    static const struct {
        const char *name;
        FloatingBuiltin kind;
    } builtins[] = {
        {.name = "__builtin_huge_val", .kind = FloatingBuiltin::Infinity},
        {.name = "__builtin_huge_valf", .kind = FloatingBuiltin::Infinity},
        {.name = "__builtin_inf", .kind = FloatingBuiltin::Infinity},
        {.name = "__builtin_inff", .kind = FloatingBuiltin::Infinity},
        {.name = "__builtin_nan", .kind = FloatingBuiltin::QuietNan},
        {.name = "__builtin_nanf", .kind = FloatingBuiltin::QuietNan},
        {.name = "__builtin_nanl", .kind = FloatingBuiltin::QuietNan},
        {.name = "__builtin_nans", .kind = FloatingBuiltin::SignalingNan},
        {.name = "__builtin_nansf", .kind = FloatingBuiltin::SignalingNan},
        {.name = "__builtin_nansl", .kind = FloatingBuiltin::SignalingNan},
        {.name = "__builtin_isinf_sign", .kind = FloatingBuiltin::InfinitySign},
        {.name = "__builtin_issignaling", .kind = FloatingBuiltin::IsSignaling},
    };
    for (const auto &builtin : builtins)
        if (strlen(builtin.name) == length &&
            !memcmp(spelling, builtin.name, length))
            return builtin.kind;
    return FloatingBuiltin::None;
}

/* the type of a letter of the C front end's builtin signatures (frontend/c/
   builtins-registry.cpp, cc_builtin_signature_type): a scalar, a vector of 16
   bytes, or a pointer to void or char (p, P, s, S); not a va_list (V, M) */
bool SemanticAnalysis::builtin_letter_type(char letter, QualifiedType &t)
{
    switch (letter) {
    case 'p':
        t = builtin_pointer(FundamentalType::Void, cv_none);
        return true;
    case 'P':
        t = builtin_pointer(FundamentalType::Void, cv_const);
        return true;
    case 's':
        t = builtin_pointer(FundamentalType::Char, cv_none);
        return true;
    case 'S':
        t = builtin_pointer(FundamentalType::Char, cv_const);
        return true;
    case 'V':
        if (tokens.files.behavior.microsoft_abi) {
            t = QualifiedType::make(
                type_table.pointer_to(QualifiedType::make(
                    type_table.fundamental(FundamentalType::Char), cv_none)),
                cv_none);
        } else if (tokens.files.behavior.va_list_is_array) {
            QualifiedType tag = QualifiedType::make(
                type_table.fundamental(FundamentalType::BuiltinVaListTag),
                cv_none);
            t = QualifiedType::make(type_table.pointer_to(tag), cv_none);
        } else {
            t = QualifiedType::make(
                type_table.fundamental(FundamentalType::BuiltinVaList),
                cv_none);
        }
        return true;
    case 'z':
        /* size_t: sizeof's type, long long where long is 32 bits */
        t = builtin_scalar(size_fundamental_type());
        return true;
    default:
        break;
    }
    const char *at = strchr(signature_letters, letter);
    if (!letter || !at)
        return false;
    t = builtin_scalar(
        signature_types[static_cast<size_t>(at - signature_letters)]);
    /* [ext:gnu_vector_size] F, B, H, I, Q and E: the x86 builtins' vectors of
       16 bytes (v4sf, v16qi, v8hi, v4si, v2di, v2df) of that element */
    if (strchr("FBHIQEUG", letter))
        t = QualifiedType::make(type_table.vector_of(t, 16 / size_of_type(t)),
                                cv_none);
    return true;
}

/* the next type of a signature (cc_builtin_signature_next): a letter, a vector
   of 8, 16, 32 or 64 bytes ('3' to '6' and its element) or a pointer ('*', '^'
   to const) */
bool SemanticAnalysis::builtin_signature_next(const char *&s, QualifiedType &t)
{
    char letter = *s++;
    if (letter == '*' || letter == '^') {
        if (!builtin_signature_next(s, t))
            return false;
        if (letter == '^')
            t = QualifiedType::make(t.unqualified(), cv_const);
        t = QualifiedType::make(type_table.pointer_to(t), cv_none);
        return true;
    }
    if (letter >= '3' && letter <= '6') {
        if (!builtin_signature_next(s, t))
            return false;
        /* [ext:gnu_vector_size] */
        t = QualifiedType::make(
            type_table.vector_of(t, (1u << (letter - '0')) / size_of_type(t)),
            cv_none);
        return true;
    }
    return builtin_letter_type(letter, t);
}

/* a builtin of vcc's C front end (frontend/c/builtins-registry.cpp): its
   function type is the table's signature when the registry has no row of
   another form, and the call lowers to the C front end's builtin node
   (gnu_compiler_builtin); the form of the registry's row says how a call
   with arguments of any type is checked.  A signature with a parameter
   this front end has no type for (a vector, a va_list) is declared as a
   function of the form `unsupported`: a call is refused naming it. */
Optional<sema::Declared>
SemanticAnalysis::compiler_builtin(uint32_t name, const char *spelling,
                                   size_t length)
{
    /* (an x86 builtin elsewhere: undeclared, as clang) */
    bool foreign = length > 15 && !memcmp(spelling, "__builtin_ia32_", 15) &&
                   !x86_64_target();
    /* (an arm builtin on x86-64 too) */
    if (length > 14 && !memcmp(spelling, "__builtin_arm_", 14) &&
        x86_64_target())
        foreign = true;
    const char *signature = cc::ast_builder_builtin_signature(spelling, length);
    uint16_t row = 0;
    Optional<const GnuBuiltin &> registered =
        gnu_builtin_find(spelling, length, row);
    if ((!signature && !registered) || foreign)
        return {};
    /* (a builtin of this front end alone has its own prototype) */
    if (registered && registered->proto[0])
        signature = registered->proto;
    if (registered && registered->form == BuiltinForm::Library)
        return {};
    QualifiedType void_type = QualifiedType::make(
        type_table.fundamental(FundamentalType::Void), cv_none);
    GnuFlags flags = GnuFlag::CompilerBuiltin;
    Optional<sema::Function> e = {};
    BuiltinForm form = BuiltinForm::Signature;
    if (registered)
        form = registered->form;
    /* a function taking anything: the form checks each call */
    if (form == BuiltinForm::Query || form == BuiltinForm::VaList ||
        form == BuiltinForm::Overflow || form == BuiltinForm::Atomic ||
        form == BuiltinForm::BitCount || form == BuiltinForm::Generic ||
        form == BuiltinForm::Launder || form == BuiltinForm::ClearPadding ||
        form == BuiltinForm::Bswapg || form == BuiltinForm::StdcBits ||
        form == BuiltinForm::Align || form == BuiltinForm::VtablePointer ||
        form == BuiltinForm::WithinLifetime || form == BuiltinForm::Invoke ||
        form == BuiltinForm::Complex) {
        QualifiedType result = void_type;
        /* (the type-generic ones have the signature's result type) */
        if (form == BuiltinForm::Generic || form == BuiltinForm::BitCount)
            builtin_letter_type(signature[0], result);
        e = declare_builtin(name, name, result, {}, true, flags);
    } else if (form == BuiltinForm::FloatingConstant) {
        QualifiedType result;
        builtin_letter_type(signature[0], result);
        QualifiedType parameter =
            builtin_pointer(FundamentalType::Char, cv_const);
        e = declare_builtin(name, name, result,
                            {&parameter, signature[1] == 'S'}, false, flags);
    } else {
        OwnedArray<QualifiedType> types_of;
        bool known = static_cast<bool>(signature);
        bool variadic = false;
        for (const char *s = signature; known && *s;) {
            bool first = s == signature;
            QualifiedType t;
            if (*s == '.') {
                variadic = !first;
                known = variadic && !s[1];
                break;
            }
            /* a parameter of type void is no scalar */
            bool nothing = *s == 'v';
            if (!builtin_signature_next(s, t) || (!first && nothing))
                known = false;
            else
                types_of.append(t);
        }
        if (known && (form == BuiltinForm::ComplexPart ||
                      form == BuiltinForm::ComplexConjugate)) {
            /* the C table's d. f. D.: the real type of the complex argument */
            QualifiedType complex_type = QualifiedType::make(
                type_table.complex_of(types_of[0]), cv_none);
            if (form == BuiltinForm::ComplexPart) {
                types_of.append(complex_type);
            } else {
                types_of[0] = complex_type;
                types_of.append(complex_type);
            }
            variadic = false;
        }
        if (known && form == BuiltinForm::Carry && types_of.size() == 4) {
            /* the C table writes the carry out as the variadic rest: a
               pointer to the type */
            types_of.append(QualifiedType::make(
                type_table.pointer_to(types_of[0]), cv_none));
            variadic = false;
        }
        if (known && !types_of.empty() && form == BuiltinForm::LibraryAlias) {
            /* the library function's own symbol, noexcept as clang's
               declaration of a library function */
            uint32_t symbol =
                tokens.files.identifiers.intern(registered->symbol,
                                                strlen(registered->symbol)) +
                1;
            e = declare_builtin(name, symbol, types_of[0],
                                {types_of.data() + 1, types_of.size() - 1},
                                variadic, GnuFlag::LibraryFunction, true);
            entity_table.set(entity_table[e.value()],
                             &EntityDetails::gnu_builtin_row, row);
            return e.value();
        }
        if (known && !types_of.empty()) {
            e = declare_builtin(name, name, types_of[0],
                                {types_of.data() + 1, types_of.size() - 1},
                                variadic, flags);
        } else {
            form = BuiltinForm::Unsupported;
            e = declare_builtin(name, name, void_type, {}, true, flags);
        }
    }
    if (form == BuiltinForm::Unsupported)
        row = gnu_builtin_unsupported_row;
    entity_table.set(entity_table[e.value()], &EntityDetails::gnu_builtin_row,
                     row);
    return e.value();
}

bool SemanticAnalysis::builtin_spelled(uint32_t name) const
{
    size_t length = 0;
    const char *spelling = tokens.files.identifiers.spelling(name - 1, &length);
    return length > 10 && !memcmp(spelling, "__builtin_", 10);
}

/*
 * The C library function __builtin_NAME declares at its first use, as clang
 * does (GCC manual 6.63): the prototype is the C front end's table's, or
 * clang's Builtins.td (frontend/c/libbuiltins.inc), its symbol the
 * library's name, and it is noexcept in C++ (the declaration <math.h> and
 * <string.h> write with __THROW is of the same type).  A prototype this
 * front end has no types for is declared as a function of the form
 * `unsupported`.
 */
Optional<sema::Declared>
SemanticAnalysis::library_function_builtin(uint32_t name, const char *spelling,
                                           size_t length)
{
    const char *signature = "", *symbol = "";
    bool clang_encoding = false;
    if (!cc::ast_builder_library_builtin(spelling + 10, length - 10, &signature,
                                         &clang_encoding, &symbol))
        return {};
    OwnedArray<QualifiedType> types_of;
    bool variadic = false, known = true;
    const char *p = signature;
    while (known && *p) {
        QualifiedType t;
        if (*p == '.') {
            variadic = true;
            break;
        }
        if (clang_encoding) {
            known = library_type(p, t);
        } else {
            known = builtin_letter_type(*p, t);
            p++;
        }
        if (known)
            types_of.append(t);
    }
    if (!known || types_of.empty()) {
        sema::Function e =
            declare_builtin(name, name, builtin_scalar(FundamentalType::Void),
                            {}, true, GnuFlag::CompilerBuiltin);
        entity_table.set(entity_table[e], &EntityDetails::gnu_builtin_row,
                         gnu_builtin_unsupported_row);
        return e;
    }
    GnuFlags flags = GnuFlag::LibraryFunction;
    /* (C17 7.22.4.1, 7.22.4.4, 7.22.4.5, 7.22.4.7) */
    static const auto noreturn_functions = std::to_array<const char *const>(
        {"abort", "exit", "_Exit", "quick_exit"});
    for (const char *f : noreturn_functions)
        if (strlen(f) == length - 10 && !memcmp(f, spelling + 10, length - 10))
            flags |= GnuFlag::Noreturn;
    /* (a row of the registry says how a constant expression folds it) */
    uint16_t row = 0;
    bool has_row = static_cast<bool>(gnu_builtin_find(spelling, length, row));
    /* (interning a name may move the spellings: spelling is not read
       after it) */
    uint32_t library = 0;
    /* a long double that is a double (Windows x64): the C library has no ceill, only ceil, as clang's */
    std::array<char, 64> double_name = {};
    size_t symbol_length = 0;
    if (symbol)
        symbol_length = strlen(symbol);
    if (symbol && tokens.files.behavior.microsoft_abi && symbol_length > 1 &&
        symbol[symbol_length - 1] == 'l' && strstr(signature, "Ld")) {
        std::array<char, 64> plain = {};
        snprintf(plain.data(), plain.size(), "%.*s",
                 static_cast<int>(symbol_length - 1), symbol);
        const char *shorter_signature = "", *shorter_symbol = "";
        bool shorter_clang = false;
        std::array<char, 64> builtin = {};
        snprintf(builtin.data(), builtin.size(), "%s", plain.data());
        if (cc::ast_builder_library_builtin(
                builtin.data(), strlen(builtin.data()), &shorter_signature,
                &shorter_clang, &shorter_symbol) &&
            shorter_symbol) {
            snprintf(double_name.data(), double_name.size(), "%s",
                     shorter_symbol);
            symbol = double_name.data();
        }
    }
    if (symbol)
        library = tokens.files.identifiers.intern(symbol, strlen(symbol)) + 1;
    else {
        /* (a copy: the table's buffer may move while it grows) */
        std::array<char, 128> plain_name = {};
        size_t plain_length = std::min(length - 10, plain_name.size() - 1);
        memcpy(plain_name.data(), spelling + 10, plain_length);
        library =
            tokens.files.identifiers.intern(plain_name.data(), plain_length) +
            1;
    }
    /* bound under its __builtin_ name: the program's own declaration of the
       library function is another */
    sema::Function e = declare_builtin(
        name, library, types_of[0], {types_of.data() + 1, types_of.size() - 1},
        variadic, flags, true);
    if (has_row)
        entity_table.set(entity_table[e], &EntityDetails::gnu_builtin_row, row);
    return e;
}

Optional<sema::Declared> SemanticAnalysis::library_builtin(uint32_t name)
{
    if (!tokens.files.behavior.has(Extension::GnuLibraryBuiltins))
        return {};
    size_t length = 0;
    /* the identifier's number is the preprocessor's plus one */
    const char *spelling = tokens.files.identifiers.spelling(name - 1, &length);
    /* [ext:gnu_library_builtins] x86-64: __rdtsc, which clang declares
       itself; a call lowers to the instruction */
    if (length == 7 && !memcmp(spelling, "__rdtsc", 7) && x86_64_target())
        return declare_builtin(
            name, name, builtin_scalar(FundamentalType::UnsignedLongLongInt),
            {}, false, {}, true);
    if (length <= 10 || memcmp(spelling, "__builtin_", 10))
        return compiler_builtin(name, spelling, length);
    /* clang's bool __builtin_is_constant_evaluated(void) (Builtins.td):
       [meta.const.eval]/1's std::is_constant_evaluated, true "if and only
       if evaluation of the call occurs within the evaluation of an
       expression or conversion that is manifestly constant-evaluated"; no
       library function: the evaluator answers true, lowering false; as
       clang's builtins, noexcept */
    static constexpr char evaluated[] = "__builtin_is_constant_evaluated";
    if (length == sizeof evaluated - 1 && !memcmp(spelling, evaluated, length))
        return declare_builtin(name, name,
                               builtin_scalar(FundamentalType::Bool), {}, false,
                               GnuFlag::IsConstantEvaluated, true);
    /* [ext:clang_builtin_functions] coroutine handle builtins */
    if (length >= 15 && !memcmp(spelling, "__builtin_coro_", 15)) {
        QualifiedType void_t = builtin_scalar(FundamentalType::Void);
        QualifiedType void_ptr =
            QualifiedType::make(type_table.pointer_to(void_t), cv_none);
        QualifiedType bool_t = builtin_scalar(FundamentalType::Bool);
        QualifiedType int_t = builtin_scalar(FundamentalType::Int);
        const char *rest = spelling + 15;
        size_t rlen = length - 15;
        if ((rlen == 6 && !memcmp(rest, "resume", 6)) ||
            (rlen == 7 && !memcmp(rest, "destroy", 7)))
            return declare_builtin(name, name, void_t, {&void_ptr, 1}, false,
                                   GnuFlag::CoroutineBuiltin);
        if (rlen == 4 && !memcmp(rest, "done", 4))
            return declare_builtin(name, name, bool_t, {&void_ptr, 1}, false,
                                   GnuFlag::CoroutineBuiltin);
        if (rlen == 4 && !memcmp(rest, "noop", 4))
            return declare_builtin(name, name, void_ptr, {}, false,
                                   GnuFlag::CoroutineBuiltin);
        if (rlen == 7 && !memcmp(rest, "promise", 7)) {
            QualifiedType params[3] = {void_ptr, int_t, bool_t};
            return declare_builtin(name, name, void_ptr, {params, 3}, false,
                                   GnuFlag::CoroutineBuiltin);
        }
    }
    if (Optional<sema::Declared> e = compiler_builtin(name, spelling, length))
        return e;
    return library_function_builtin(name, spelling, length);
}

/* whether the spelling has the text in it */
static bool spelled_with(const char *spelling, size_t length, const char *text)
{
    return static_cast<bool>(memmem(spelling, length, text, strlen(text)));
}

/*
 * [ext:gnu_library_builtins] __builtin_va_start (ap, last), __builtin_va_end
 * (ap) and __builtin_va_copy (dest, src) (GCC manual 6.55; clang's Sema's
 * SemaBuiltinVAStart, SemaBuiltinVACopy): "void" calls whose va_list
 * arguments are lvalues of type __builtin_va_list (the type the AAPCS64
 * record is).  __builtin_c23_va_start takes the last parameter's name
 * too, or alone.  A call in a function that is not
 * variadic is ill-formed, as in clang.
 */
AnalysisResult
SemanticAnalysis::va_list_builtin_result(SyntaxRef n, sema::Function called,
                                         int which,
                                         const OwnedArray<SemanticIndex> &nodes)
{
    size_t expected = 1;
    if (which == 4)
        expected = 2;
    bool right = nodes.size() == expected;
    if (which == 1)
        right = nodes.size() == 2;
    if (which == 2)
        right = nodes.size() == 1 || nodes.size() == 2;
    if (which == 5)
        return not_supported_builtin(n, "ext.gnu", called,
                                     "is the Microsoft va_list builtin, which "
                                     "has no lowering for this target");
    if (!right)
        return ill_formed(n,
                          "a va_list builtin takes the arguments its form does",
                          "ext.gnu");
    /* clang: "'va_start' used in function with fixed args" */
    if ((which == 1 || which == 2) && function_state.active &&
        function_state.function &&
        type_table[entity_table[function_state.function].type.unqualified()]
                .kind == Type::Kind::Function &&
        !signature(index_of(function_state.function)).variadic())
        return ill_formed(n, "'va_start' used in function with fixed args",
                          "ext.gnu");
    size_t lists = 1;
    if (which == 4)
        lists = 2;
    for (size_t i = 0; i < lists; i++) {
        /* (the object the lvalue-to-rvalue conversion of the argument
           reads: its cv-qualification is the argument's) */
        SemanticIndex object = nodes[i];
        while (
            semantics[object].kind == SemanticNode::Kind::Conversion &&
            (semantics[object].conversion() == ConversionKind::LvalueToRvalue ||
             semantics[object].conversion() == ConversionKind::ArrayToPointer))
            object = semantics[object]
                         .as<SemanticNode::Kind::Conversion>()
                         .operand();
        QualifiedType t = semantics[object].type;
        /* (a template's own va_list is dependent: analysed when it is
           instantiated) */
        if (depends_on_template_parameter(t))
            return not_supported_because(
                n, "temp.dep.constexpr",
                "a va_list builtin on a va_list of dependent type");
        /* (the lvalue-to-rvalue conversion argument passing applied is
           the lowering's no-op: the node under it is the object) */
        Qualifiers list_cv = cv_none;
        if (!is_va_list(t, list_cv))
            return ill_formed(n,
                              "argument is of type that "
                              "is not 'va_list'",
                              "ext.gnu");
        /* "binding reference of type '__builtin_va_list' to value of type
           'const __builtin_va_list' drops 'const' qualifier" */
        bool written = which != 4 || i == 0;
        if (written && list_cv.has(cv_const))
            return ill_formed(n,
                              "a va_list argument that is written shall not "
                              "be const",
                              "ext.gnu");
    }
    return AnalysisResult::WellFormed;
}

/*
 * [ext:gnu_library_builtins] __builtin_add_overflow (a, b, &r) and the
 * subtraction and multiplication ones (GCC manual 6.56, Integer Overflow
 * Builtins; clang's SemaBuiltinOverflow): "These built-in functions promote
 * the first two operands into infinite precision signed type and perform
 * addition on those promoted operands.  The result is then cast to the type
 * the pointer argument points to and stored there.  If the stored result is
 * equal to the infinite precision result, the built-in functions return
 * false, otherwise they return true."  The operands are of integer type
 * (bool and enumerations too, as clang accepts), the result a pointer to a
 * non-const integer type, other than bool.  The typed forms (__builtin_saddl_overflow, ...)
 * take one type for the operands and the result, int, long, long long or
 * their unsigned ones; the operands are converted to it when lowered.
 */
AnalysisResult SemanticAnalysis::overflow_builtin_result(
    SyntaxRef n, sema::Function called, const char *spelling, size_t length,
    const OwnedArray<SemanticIndex> &nodes, QualifiedType &result)
{
    if (nodes.size() != 3)
        return ill_formed(n,
                          "an overflow builtin takes two operands and a "
                          "pointer to the result",
                          "ext.gnu");
    const char *signature = cc::ast_builder_builtin_signature(spelling, length);
    FundamentalType typed = FundamentalType::None;
    if (signature && signature[1] != '.')
        typed = signature_types[strchr(signature_letters, signature[1]) -
                                signature_letters];
    for (size_t i = 0; i < 2; i++) {
        QualifiedType t = semantics[nodes[i]].type;
        FundamentalType f = fundamental_of(t);
        if (f == FundamentalType::None && !enumeration_of(t))
            return not_supported_builtin(
                n, "ext.gnu", called,
                "with an operand of a type that is neither an integer nor an "
                "enumeration");
        if (!enumeration_of(t) && !fundamental_type_is_integral(f)) {
            /* the typed forms convert any arithmetic operand */
            if (typed == FundamentalType::None)
                return ill_formed(n,
                                  "operand argument to overflow builtin must "
                                  "be an integer",
                                  "ext.gnu");
            return not_supported_builtin(
                n, "ext.gnu", called,
                "typed form with an operand that is not an integer");
        }
    }
    QualifiedType third = semantics[nodes[2]].type;
    if (!is_pointer(third))
        return ill_formed(n,
                          "result argument to overflow builtin must be a "
                          "pointer to a non-const integer type",
                          "ext.gnu");
    QualifiedType pointee = type_table[third.unqualified()].operand;
    FundamentalType f = fundamental_of(pointee);
    if (f == FundamentalType::None && !enumeration_of(pointee))
        return not_supported_builtin(n, "ext.gnu", called,
                                     "with a result of a type that is neither "
                                     "an integer nor an enumeration");
    if (pointee.cv().has(cv_const) ||
        (!enumeration_of(pointee) && !fundamental_type_is_integral(f)))
        return ill_formed(n,
                          "result argument to overflow builtin must be a "
                          "pointer to a non-const integer type",
                          "ext.gnu");
    /* (a bool result: the code generator compares the stored byte with the
       exact value, clang the one bit: not supported) */
    if (f == FundamentalType::Bool)
        return not_supported_builtin(n, "ext.gnu", called,
                                     "with a bool result");
    if (typed != FundamentalType::None && f != typed)
        return ill_formed(n,
                          "the result argument of a typed overflow builtin "
                          "points to its type",
                          "ext.gnu");
    result = QualifiedType::make(type_table.fundamental(FundamentalType::Bool),
                                 cv_none);
    return AnalysisResult::WellFormed;
}

/*
 * [ext:gnu_library_builtins] a call of an __atomic_*, __sync_* or
 * __c11_atomic_* builtin (GCC manual 6.55, 6.56; clang's Builtins.td, Sema's
 * SemaAtomicOpsOverloaded): "The first argument is a pointer to an object
 * of integral or pointer type of 1, 2, 4 or 8 bytes" (the generic forms any
 * scalar one); the call's type is by the builtin (cc_builtin_atomic_shape)
 * void, bool or the type the first argument points to without its
 * cv-qualifiers; the value arguments are converted to it when lowered.
 * What these rules do not cover is not supported.
 */
AnalysisResult
SemanticAnalysis::atomic_builtin_result(SyntaxRef n, sema::Function called,
                                        const OwnedArray<SemanticIndex> &nodes,
                                        QualifiedType &result)
{
    size_t length = 0;
    const char *spelling = tokens.files.identifiers.spelling(
        entity_table[called].name - 1, &length);
    const GnuBuiltin &row =
        gnu_builtin_at(entity_table[called].details().gnu_builtin_row);
    switch (row.form) {
    case BuiltinForm::Query:
        return query_builtin_result(n, called, row.which, nodes, result);
    case BuiltinForm::VaList: {
        VTRY(r, va_list_builtin_result(n, called, row.which, nodes));
        result = QualifiedType::make(
            type_table.fundamental(FundamentalType::Void), cv_none);
        return AnalysisResult::WellFormed;
    }
    case BuiltinForm::Overflow:
        return overflow_builtin_result(n, called, spelling, length, nodes,
                                       result);
    case BuiltinForm::Complex:
        return complex_result(n, called, nodes, result);
    case BuiltinForm::Launder:
        return launder_result(n, called, nodes, result);
    case BuiltinForm::ClearPadding:
        return clear_padding_result(n, called, nodes, result);
    case BuiltinForm::Bswapg:
        return bswapg_result(n, called, nodes, result);
    case BuiltinForm::Align:
        return align_result(n, called, nodes, result);
    case BuiltinForm::VtablePointer:
        return vtable_pointer_result(n, called, nodes, result);
    case BuiltinForm::WithinLifetime: {
        /* (clang declares it from C++20 only, by its __has_builtin
           answers: before, the name is undeclared) */
        const char *within = "__builtin_is_within_lifetime";
        if (!clang_has_builtin(tokens.files.behavior, within, strlen(within)))
            return ill_formed(n, "use of an undeclared identifier",
                              "basic.lookup.unqual");
    }
        /* [basic.life] needs the object a pointer designates, which for a
           union's members (one offset) a pointer value does not say */
        return not_supported_builtin(n, "ext.clang", called,
                                     "whose answer needs the subobject a "
                                     "pointer designates: a constant pointer "
                                     "value of the evaluator keeps no "
                                     "member of a union (they share one "
                                     "offset) and no lifetime for others");
    case BuiltinForm::StdcBits:
        return stdc_bits_result(n, called, nodes, result);
    case BuiltinForm::Atomic:
        break;
    default:
        return not_supported_builtin(
            n, "ext.gnu", called,
            "has a signature whose parameter types are not supported");
    }
    int written = 0, kind = 0;
    if (!cc::ast_builder_atomic_shape(spelling, length, &written, &kind))
        return not_supported_builtin(n, "ext.gnu", called,
                                     "is not an atomic builtin of the C "
                                     "front end");
    if (nodes.size() != static_cast<size_t>(written))
        return ill_formed(n,
                          "an atomic builtin takes the arguments its form "
                          "does",
                          "ext.gnu");
    QualifiedType pointee;
    if (written > 0) {
        QualifiedType first = semantics[nodes[0]].type;
        if (!is_pointer(first))
            return ill_formed(n,
                              "address argument to atomic builtin must be a "
                              "pointer",
                              "ext.gnu");
        pointee = QualifiedType::make(
            type_table[first.unqualified()].operand.unqualified(), cv_none);
        /* [ext:clang_atomic] clang's SemaAtomicOpsOverloaded: a
           __c11_atomic builtin takes a pointer to an atomic object (the
           macros of clang's and vcc's <stdatomic.h> pass &a) and operates
           on its value type; the GNU forms take no atomic object */
        bool atomic_object =
            type_table[pointee.unqualified()].kind == Type::Kind::Atomic;
        bool c11 = spelled_with(spelling, length, "__c11_");
        if (c11 && !atomic_object)
            return ill_formed(n,
                              "address argument to atomic operation must be "
                              "a pointer to _Atomic type",
                              "ext.clang");
        if (!c11 && atomic_object)
            return ill_formed(n,
                              "address argument to atomic operation must be "
                              "a pointer to integer, pointer or supported "
                              "floating point type",
                              "ext.clang");
        if (atomic_object) {
            TypeIndex value = atomic_value_type(pointee);
            /* a class value is only moved */
            if (!value && !spelled_with(spelling, length, "fetch"))
                value = atomic_class_value_type(pointee);
            if (!value)
                return not_supported_because(n, "ext.clang",
                                             "an atomic builtin on an _Atomic "
                                             "object with no value type");
            pointee = QualifiedType::make(value, cv_none);
        }
        FundamentalType f = fundamental_of(pointee);
        bool pointer = is_pointer(pointee);
        /* an unscoped enumeration is its underlying integer ([dcl.enum]/5:
           clang rejects a scoped one, but for the __c11_atomic forms that
           only move values) */
        if (auto enumeration = enumeration_of(pointee)) {
            bool moves =
                c11 && !spelled_with(spelling, length, "__c11_atomic_fetch_");
            /* (the generic __atomic_load, _store, _exchange and
               _compare_exchange take any trivially copyable object, a
               scoped enumeration's: libstdc++'s atomic<Enum>) */
            if (!c11 && !spelled_with(spelling, length, "_n") &&
                !spelled_with(spelling, length, "__sync_") &&
                !spelled_with(spelling, length, "fetch"))
                moves = true;
            if (scoped_enumeration(pointee) && !moves)
                return ill_formed(n,
                                  "address argument to atomic operation must "
                                  "be a pointer to integer, pointer or "
                                  "supported floating point type",
                                  "ext.clang");
            f = enumeration->underlying();
        }
        /* the generic forms take an object of any trivially copyable class
           type that is as large as an atomic one ([intro.object]) */
        bool generic_form = !spelled_with(spelling, length, "_n") &&
                            !spelled_with(spelling, length, "__c11_") &&
                            !spelled_with(spelling, length, "__sync_");
        bool class_object =
            type_table[pointee.unqualified()].kind == Type::Kind::ClassType;
        QualifiedType moved_class = pointee;
        if (class_object && c11)
            f = FundamentalType::UnsignedLongInt;
        if (class_object && generic_form) {
            const sema::Class c = class_of(pointee);
            if (!class_trivially_copyable(c))
                return not_supported_builtin(
                    n, "ext.gnu", called,
                    "on an object of a class that is not "
                    "trivially copyable");
            require_complete(c);
            uint64_t bytes = c.byte_size();
            if (bytes != 1 && bytes != 2 && bytes != 4 && bytes != 8 &&
                bytes != 16)
                return not_supported_builtin(
                    n, "ext.gnu", called,
                    "on an object of a class whose size is not 1, 2, 4, 8 or "
                    "16 bytes");
            f = FundamentalType::UnsignedLongInt;
        }
        if (!pointer &&
            (f == FundamentalType::None || f == FundamentalType::Void ||
             f == FundamentalType::StdNullptrT ||
             fundamental_type_width(tokens.files.behavior, f) > 64))
            return not_supported_builtin(
                n, "ext.gnu", called,
                "on an object that is not an integer, a pointer or a floating "
                "type of at most 64 bits");
        /* the operations that compute: an integer (a pointer for the
           additive ones) */
        bool computes = spelled_with(spelling, length, "fetch");
        bool selecting = spelled_with(spelling, length, "max") ||
                         spelled_with(spelling, length, "min") ||
                         spelled_with(spelling, length, "nand");
        if (computes && ((pointer && selecting) ||
                         (!pointer && (!fundamental_type_is_integral(f) ||
                                       f == FundamentalType::Bool))))
            return not_supported_builtin(
                n, "ext.gnu", called,
                "with an operation its operand type does not take");
        /* the arguments that are pointers to the object's type: the
           generic __atomic_load, __atomic_store, __atomic_exchange and
           __atomic_compare_exchange take them in place of values */
        size_t pointers = 0;
        bool generic = !spelled_with(spelling, length, "_n") &&
                       !spelled_with(spelling, length, "__c11_") &&
                       !spelled_with(spelling, length, "__sync_");
        if (spelled_with(spelling, length, "compare_exchange")) {
            pointers = 1;
            if (generic)
                pointers = 2;
        } else if (generic && (spelled_with(spelling, length, "load") ||
                               spelled_with(spelling, length, "store")))
            pointers = 1;
        else if (generic && spelled_with(spelling, length, "exchange"))
            pointers = 2;
        for (size_t i = 1; i < nodes.size(); i++) {
            QualifiedType t = semantics[nodes[i]].type;
            if (i <= pointers && !is_pointer(t))
                return ill_formed(n,
                                  "an argument of an atomic builtin must be "
                                  "a pointer",
                                  "ext.gnu");
            /* (an unscoped enumeration converts to an integer: the
               memory_order of <stdatomic.h>) */
            if (fundamental_of(t) == FundamentalType::None && !is_pointer(t) &&
                !enumeration_of(t) &&
                !(class_object && c11 &&
                  t.unqualified() == moved_class.unqualified()))
                return not_supported_builtin(
                    n, "ext.gnu", called,
                    "with an argument that is not an arithmetic, enumeration "
                    "or pointer value");
        }
    }
    switch (kind) {
    case 1:
        result = QualifiedType::make(
            type_table.fundamental(FundamentalType::Bool), cv_none);
        break;
    case 2:
        result = pointee;
        break;
    case 3:
        result = QualifiedType::make(
            type_table.fundamental(FundamentalType::Int), cv_none);
        break;
    case 4:
        result = QualifiedType::make(
            type_table.fundamental(FundamentalType::UnsignedInt), cv_none);
        break;
    default:
        result = QualifiedType::make(
            type_table.fundamental(FundamentalType::Void), cv_none);
        break;
    }
    return AnalysisResult::WellFormed;
}

/*
 * [ext:gnu_library_builtins] _Complex T __builtin_complex (T real, T imag)
 * (GCC manual 6.14, "Complex Numbers": "The two operands must have the same
 * real floating-point type, and the result has the corresponding complex
 * type"): not a constant expression's operands' conversion; each operand
 * keeps its type.
 */
AnalysisResult
SemanticAnalysis::complex_result(SyntaxRef n, Optional<sema::Declared>,
                                 const OwnedArray<SemanticIndex> &nodes,
                                 QualifiedType &result)
{
    if (nodes.size() != 2)
        return ill_formed(n, "__builtin_complex takes two arguments",
                          "ext.gnu");
    QualifiedType a = semantics[nodes[0]].type;
    QualifiedType b = semantics[nodes[1]].type;
    if (depends_on_template_parameter(a) || depends_on_template_parameter(b))
        return not_supported_because(
            n, "temp.dep.constexpr",
            "__builtin_complex with a dependent argument");
    FundamentalType f = fundamental_of(a);
    if (a.unqualified() != b.unqualified())
        return ill_formed(n,
                          "the operands of __builtin_complex shall have the "
                          "same type",
                          "ext.gnu");
    if (f != FundamentalType::Float && f != FundamentalType::Double &&
        f != FundamentalType::LongDouble)
        return ill_formed(n,
                          "the operands of __builtin_complex shall have real "
                          "floating-point type",
                          "ext.gnu");
    result = QualifiedType::make(
        type_table.complex_of(QualifiedType::make(a.unqualified(), cv_none)),
        cv_none);
    return AnalysisResult::WellFormed;
}

/*
 * [ext:clang_builtin_functions] T *__builtin_launder(T *) (clang's
 * Builtins.td, custom type checking): "std::launder" of [ptr.launder], the
 * pointer to the object that is in the storage the argument points to;
 * clang rejects an argument that is not a pointer to an object type (a
 * function pointer, a void pointer).  The call has the argument's type.
 */
AnalysisResult
SemanticAnalysis::launder_result(SyntaxRef n, sema::Function called,
                                 const OwnedArray<SemanticIndex> &nodes,
                                 QualifiedType &result)
{
    if (nodes.size() != 1)
        return ill_formed(n, "__builtin_launder takes one argument",
                          "ext.clang");
    QualifiedType t = semantics[nodes[0]].type;
    if (depends_on_template_parameter(t))
        return not_supported_because(
            n, "temp.dep.constexpr",
            "__builtin_launder of a dependent argument");
    if (!is_pointer(t))
        return ill_formed(n,
                          "the argument of __builtin_launder shall be a "
                          "pointer to an object type",
                          "ext.clang");
    QualifiedType pointee = type_table[t.unqualified()].operand;
    if (type_table[pointee.unqualified()].kind == Type::Kind::Function ||
        fundamental_of(pointee) == FundamentalType::Void)
        return ill_formed(n,
                          "the argument of __builtin_launder shall be a "
                          "pointer to an object type",
                          "ext.clang");
    result = QualifiedType::make(t.unqualified(), cv_none);
    return AnalysisResult::WellFormed;
}

/* [ext:clang_builtin_functions] void __builtin_clear_padding(T *) */
AnalysisResult
SemanticAnalysis::clear_padding_result(SyntaxRef n, sema::Function called,
                                       const OwnedArray<SemanticIndex> &nodes,
                                       QualifiedType &result)
{
    (void)called;
    if (nodes.size() != 1)
        return ill_formed(n, "__builtin_clear_padding takes one argument",
                          "ext.clang");
    QualifiedType t = semantics[nodes[0]].type;
    if (depends_on_template_parameter(t))
        return not_supported_because(
            n, "temp.dep.constexpr",
            "__builtin_clear_padding of a dependent argument");
    if (!is_pointer(t))
        return ill_formed(n,
                          "the argument of __builtin_clear_padding shall be a "
                          "pointer to an object type",
                          "ext.clang");
    QualifiedType pointee = type_table[t.unqualified()].operand;
    if (type_table[pointee.unqualified()].kind == Type::Kind::Function ||
        fundamental_of(pointee) == FundamentalType::Void)
        return ill_formed(n,
                          "the argument of __builtin_clear_padding shall be a "
                          "pointer to an object type",
                          "ext.clang");
    /* (so no object with a virtual table pointer to keep) */
    QualifiedType element = pointee;
    element = element_type(element);
    const Type &held = type_table[element.unqualified()];
    /* clang's exception: the address of a variable that is the whole
       object (no reference, no pointer to what may be a base) */
    const SemanticNode &argument = semantics[nodes[0]];
    bool complete = false;
    if (argument.kind == SemanticNode::Kind::Address &&
        semantics[argument.as<SemanticNode::Kind::Address>().operand()].kind ==
            SemanticNode::Kind::Entity) {
        QualifiedType declared =
            entity_table
                [semantics[argument.as<SemanticNode::Kind::Address>().operand()]
                     .entity_a()]
                    .type;
        complete = declared.unqualified() == pointee.unqualified();
    }
    if (held.kind == Type::Kind::ClassType && !complete &&
        !class_trivially_copyable(class_of(held.entity)))
        return ill_formed(n,
                          "the argument of __builtin_clear_padding shall be a "
                          "pointer to a trivially copyable type",
                          "ext.clang");
    result = QualifiedType::make(type_table.fundamental(FundamentalType::Void),
                                 cv_none);
    return AnalysisResult::WellFormed;
}

/*
 * [ext:clang_builtin_functions] T __builtin_bswapg(T) (clang's
 * Builtins.td, custom type checking): the bytes of an integer of a multiple
 * of 8 bits in the opposite order; the call has the argument's type.
 */
AnalysisResult
SemanticAnalysis::bswapg_result(SyntaxRef n, sema::Function called,
                                const OwnedArray<SemanticIndex> &nodes,
                                QualifiedType &result)
{
    if (nodes.size() != 1)
        return ill_formed(n, "__builtin_bswapg takes one argument",
                          "ext.clang");
    QualifiedType t = semantics[nodes[0]].type;
    FundamentalType f = fundamental_of(t);
    /* an unscoped enumeration as its underlying integer */
    if (type_table[t.unqualified()].kind == Type::Kind::Enumeration &&
        !scoped_enumeration(t))
        f = as_enumeration(declared_or_none(type_table[t.unqualified()].entity))
                ->properties()
                .underlying;
    if (depends_on_template_parameter(t))
        return not_supported_because(
            n, "temp.dep.constexpr",
            "__builtin_bswapg of a dependent argument");
    const struct Type &written = type_table[t.unqualified()];
    bool bit_int = written.kind == Type::Kind::BitInt;
    if (!bit_int &&
        (f == FundamentalType::None || !fundamental_type_is_integral(f)))
        return ill_formed(n,
                          "the argument of __builtin_bswapg shall be an "
                          "integer",
                          "ext.clang");
    unsigned width = 0;
    if (bit_int)
        width = static_cast<unsigned>(written.bound);
    else
        width = fundamental_type_width(tokens.files.behavior, f);
    /* (a bool has one byte of storage, and swapping it changes nothing) */
    if (f == FundamentalType::Bool)
        width = 8;
    if (bit_int && width != 8 && width % 16)
        return ill_formed(n,
                          "a _BitInt argument of __builtin_bswapg shall have "
                          "a multiple of 16 bits",
                          "ext.clang");
    if (width % 8 || width > 64)
        return not_supported_builtin(n, "ext.clang", called,
                                     "of an integer wider than 64 bits or of a "
                                     "width that is not a multiple of 8");
    result = QualifiedType::make(t.unqualified(), cv_none);
    return AnalysisResult::WellFormed;
}

/*
 * [ext:clang_builtin_functions] __builtin_align_up(x, alignment),
 * __builtin_align_down and bool __builtin_is_aligned (clang's
 * Builtins.td, custom type checking): x an integer (not bool) or a pointer
 * to an object or void, alignment an integer; the call has x's type (a
 * bool for is_aligned).  A constant alignment shall be a power of two
 * of at most the operand type's top bit; other operands are ill-formed
 * (clang's errors).
 */
AnalysisResult
SemanticAnalysis::align_result(SyntaxRef n, sema::Function called,
                               const OwnedArray<SemanticIndex> &nodes,
                               QualifiedType &result)
{
    const GnuBuiltin &row =
        gnu_builtin_at(entity_table[called].details().gnu_builtin_row);
    if (nodes.size() != 2)
        return ill_formed(n, "the builtin takes two arguments", "ext.clang");
    QualifiedType t = semantics[nodes[0]].type;
    QualifiedType a = semantics[nodes[1]].type;
    if (depends_on_template_parameter(t) || depends_on_template_parameter(a))
        return not_supported_because(
            n, "temp.dep.constexpr",
            "an alignment builtin with a dependent argument");
    FundamentalType f = fundamental_of(t);
    bool integer = f != FundamentalType::None &&
                   fundamental_type_is_integral(f) &&
                   f != FundamentalType::Bool;
    const struct Type &tk = type_table[t.unqualified()];
    bool pointer = tk.kind == Type::Kind::Pointer;
    if (pointer) {
        Type::Kind ok = type_table[tk.operand.unqualified()].kind;
        if (ok == Type::Kind::Function)
            pointer = false;
    }
    if (!integer && !pointer)
        return ill_formed(n,
                          "operand of a type where arithmetic or pointer "
                          "type is required",
                          "ext.clang");
    FundamentalType af = fundamental_of(a);
    if (af == FundamentalType::None || !fundamental_type_is_integral(af) ||
        af == FundamentalType::Bool)
        return ill_formed(n, "used a type where integer is required",
                          "ext.clang");
    /* a constant alignment is at least 1, a power of two and at most the
       operand type's top bit (clang's errors) */
    ConstantValue v;
    if (evaluate_value(nodes[1], v) == Constness::Constant &&
        v.kind == ConstantValue::Kind::Integer) {
        auto width = static_cast<unsigned>(size_of_type(t) * 8);
        if (integer)
            width = fundamental_type_width(tokens.files.behavior, f);
        if (fundamental_type_is_signed(tokens.files.behavior, af) &&
            static_cast<common::Int128>(v.integer) < 1)
            return ill_formed(n, "requested alignment must be 1 or greater",
                              "ext.clang");
        if (!v.integer)
            return ill_formed(n, "requested alignment must be 1 or greater",
                              "ext.clang");
        if (v.integer > (static_cast<common::UInt128>(1) << (width - 1)))
            return ill_formed(n, "requested alignment is too big", "ext.clang");
        if (!(v.integer && !(v.integer & (v.integer - 1))))
            return ill_formed(n, "requested alignment is not a power of 2",
                              "ext.clang");
    }
    if (row.which == 2) {
        result = QualifiedType::make(
            type_table.fundamental(FundamentalType::Bool), cv_none);
        return AnalysisResult::WellFormed;
    }
    result = QualifiedType::make(t.unqualified(), cv_none);
    return AnalysisResult::WellFormed;
}

/*
 * [ext:clang_builtin_functions] const void *__builtin_get_vtable_pointer(p)
 * (clang's Builtins.td, custom type checking, C++): p a pointer (or an array,
 * which decays) to a complete polymorphic class; the result is the virtual
 * table pointer stored in the object, a `const void *`.
 */
AnalysisResult
SemanticAnalysis::vtable_pointer_result(SyntaxRef n, sema::Function called,
                                        const OwnedArray<SemanticIndex> &nodes,
                                        QualifiedType &result)
{
    (void)called;
    if (nodes.size() != 1)
        return ill_formed(n, "__builtin_get_vtable_pointer takes one argument",
                          "ext.clang");
    QualifiedType t = semantics[nodes[0]].type;
    if (depends_on_template_parameter(t))
        return not_supported_because(
            n, "temp.dep.constexpr",
            "__builtin_get_vtable_pointer of a dependent argument");
    const struct Type &tk = type_table[t.unqualified()];
    QualifiedType pointee;
    if (tk.kind == Type::Kind::Pointer || tk.kind == Type::Kind::Array)
        pointee = tk.operand;
    else
        return ill_formed(n,
                          "__builtin_get_vtable_pointer requires an argument "
                          "of class pointer type",
                          "ext.clang");
    if (type_table[pointee.unqualified()].kind != Type::Kind::ClassType)
        return ill_formed(n,
                          "__builtin_get_vtable_pointer requires an argument "
                          "of class pointer type",
                          "ext.clang");
    if (!require_complete(pointee))
        return ill_formed(n,
                          "__builtin_get_vtable_pointer requires an argument "
                          "with a complete type",
                          "ext.clang");
    Optional<sema::Class> cls = as_class(pointee);
    if (!cls || !cls->polymorphic())
        return ill_formed(n,
                          "__builtin_get_vtable_pointer requires an argument "
                          "of polymorphic class pointer type",
                          "ext.clang");
    result = QualifiedType::make(
        type_table.pointer_to(QualifiedType::make(
            type_table.fundamental(FundamentalType::Void), cv_const)),
        cv_none);
    return AnalysisResult::WellFormed;
}

/*
 * [ext:gnu_library_builtins] C23's <stdbit.h> functions as clang's
 * __builtin_stdc_* (C23 7.18) and __builtin_bitreverseg, one rule for the
 * family: the first argument is a scalar unsigned integer (bitreverseg:
 * any integer), not a bool except for the rotations and bitreverseg; a
 * rotation's second argument is any integer.  The call has the unsigned int
 * of the counts, the bool of has_single_bit, or the first argument's type
 * (bit_ceil, bit_floor, the rotations, bitreverseg).
 */
AnalysisResult
SemanticAnalysis::stdc_bits_result(SyntaxRef n, sema::Function called,
                                   const OwnedArray<SemanticIndex> &nodes,
                                   QualifiedType &result)
{
    const GnuBuiltin &row =
        gnu_builtin_at(entity_table[called].details().gnu_builtin_row);
    auto op = static_cast<BuiltinStdcOp>(row.which);
    bool rotation =
        op == BuiltinStdcOp::RotateLeft || op == BuiltinStdcOp::RotateRight;
    bool reverse = op == BuiltinStdcOp::Bitreverse;
    size_t wanted = 1;
    if (rotation)
        wanted = 2;
    if (nodes.size() != wanted)
        return ill_formed(n, "wrong number of arguments to a bit function",
                          "ext.gnu");
    QualifiedType first = semantics[nodes[0]].type;
    FundamentalType f = fundamental_of(first);
    if (depends_on_template_parameter(first))
        return not_supported_because(
            n, "temp.dep.constexpr",
            "a bit function builtin with a dependent argument");
    if (f == FundamentalType::None)
        return not_supported_builtin(n, "ext.gnu", called,
                                     "of an operand that is not an integer");
    if (!fundamental_type_is_integral(f))
        return ill_formed(n, "1st argument must be a scalar integer type",
                          "ext.gnu");
    if (!reverse && fundamental_type_is_signed(tokens.files.behavior, f))
        return ill_formed(n,
                          "1st argument must be a scalar unsigned integer "
                          "type",
                          "ext.gnu");
    if (!reverse && !rotation && f == FundamentalType::Bool)
        return ill_formed(n,
                          "1st argument must not be a boolean or "
                          "enumeration type",
                          "ext.gnu");
    if (rotation) {
        FundamentalType g = fundamental_of(semantics[nodes[1]].type);
        if (g == FundamentalType::None)
            return not_supported_builtin(
                n, "ext.gnu", called,
                "with a rotation count that is not an integer");
        if (!fundamental_type_is_integral(g))
            return ill_formed(n, "2nd argument must be a scalar integer type",
                              "ext.gnu");
    }
    switch (op) {
    case BuiltinStdcOp::HasSingleBit:
        result = QualifiedType::make(
            type_table.fundamental(FundamentalType::Bool), cv_none);
        break;
    case BuiltinStdcOp::BitCeil:
    case BuiltinStdcOp::BitFloor:
    case BuiltinStdcOp::RotateLeft:
    case BuiltinStdcOp::RotateRight:
    case BuiltinStdcOp::Bitreverse:
        result = QualifiedType::make(first.unqualified(), cv_none);
        break;
    default:
        result = QualifiedType::make(
            type_table.fundamental(FundamentalType::UnsignedInt), cv_none);
        break;
    }
    return AnalysisResult::WellFormed;
}

/* the value of a stdc_bits call, on the first argument's width in bits (a
   bool's rotation and reversal have one bit): C23 7.18.2-7.18.14 */
Constness SemanticAnalysis::evaluate_stdc_bits(ConstantEvaluation &state,
                                               int which,
                                               const SemanticNode &call,
                                               ConstantValue &v)
{
    auto invocation = call.as<SemanticNode::Kind::Call>();
    NodeList items = semantics.nodes(invocation.arguments_first());
    std::array<ConstantValue, 2> x;
    for (uint32_t i = 0; i < invocation.arguments_count() && i < 2; i++) {
        Constness c = evaluate_node(state, items[i], x[i]);
        if (c != Constness::Constant)
            return c;
        if (x[i].kind != ConstantValue::Kind::Integer)
            return Constness::Unknown;
    }
    FundamentalType f = fundamental_of(semantics[items[0]].type);
    unsigned width = fundamental_type_width(tokens.files.behavior, f);
    if (f == FundamentalType::Bool)
        width = 1;
    /* a count of a signed type is negative by its value */
    common::UInt128 count = 0;
    bool negative = false;
    if (invocation.arguments_count() > 1) {
        FundamentalType g = fundamental_of(semantics[items[1]].type);
        count = x[1].integer;
        negative = fundamental_type_is_signed(tokens.files.behavior, g) &&
                   static_cast<common::Int128>(count) < 0;
    }
    common::UInt128 r = 0;
    if (!vfold_stdc(which, x[0].integer, width, count, negative, &r))
        return Constness::NotConstant;
    v = ConstantValue();
    v.kind = ConstantValue::Kind::Integer;
    v.integer =
        evaluated_integer(tokens.files.behavior, fundamental_of(call.type), r);
    return Constness::Constant;
}

/*
 * [ext:clang_builtin_functions] the value of __builtin_align_up,
 * __builtin_align_down and __builtin_is_aligned: of an integer, modulo the
 * operand's type, (x + a - 1) & ~(a - 1), x & ~(a - 1), x & (a - 1) == 0,
 * for a power of two a of at most 2^(width-1) (clang: other alignments are
 * not constant).  Of a pointer, clang's rule on what the object's
 * alignment tells: the pointer itself where its alignment at its offset
 * is a, the pointer moved to the aligned offset where the object's is,
 * true or false for is_aligned the same way; any other is not constant
 * ("cannot constant evaluate the result of adjusting alignment").
 */
Constness SemanticAnalysis::evaluate_align(ConstantEvaluation &state, int which,
                                           const SemanticNode &call,
                                           ConstantValue &v)
{
    auto invocation = call.as<SemanticNode::Kind::Call>();
    NodeList items = semantics.nodes(invocation.arguments_first());
    if (invocation.arguments_count() != 2)
        return Constness::Unknown;
    QualifiedType t = semantics[items[0]].type;
    bool pointer = type_table[t.unqualified()].kind == Type::Kind::Pointer;
    FundamentalType f = fundamental_of(t);
    if (!pointer &&
        (f == FundamentalType::None || !fundamental_type_is_integral(f)))
        return Constness::Unknown;
    std::array<ConstantValue, 2> x;
    for (uint32_t i = 0; i < 2; i++) {
        Constness c = evaluate_node(state, items[i], x[i]);
        if (c != Constness::Constant)
            return c;
    }
    if (x[1].kind != ConstantValue::Kind::Integer)
        return Constness::Unknown;
    unsigned width = 0;
    if (pointer)
        width = static_cast<unsigned>(size_of_type(t) * 8);
    else
        width = fundamental_type_width(tokens.files.behavior, f);
    FundamentalType g = fundamental_of(semantics[items[1]].type);
    if (g == FundamentalType::None || !width)
        return Constness::Unknown;
    common::UInt128 a = x[1].integer;
    /* [impl.clang] clang's constant evaluation of the alignment: "requested
       alignment is not a positive power of two", or one above what the
       operand's type has room for, is not a constant expression */
    if ((fundamental_type_is_signed(tokens.files.behavior, g) &&
         static_cast<common::Int128>(a) <= 0) ||
        !(a && !(a & (a - 1))) || /* NOLINT(modernize-use-std-bit): UInt128 */
        a > (static_cast<common::UInt128>(1) << (width - 1)))
        return Constness::NotConstant;
    if (pointer && x[0].kind == ConstantValue::Kind::Pointer && x[0].literal) {
        uint64_t base = alignment_of_type(type_table[t.unqualified()].operand);
        if (!base)
            base = 1;
        if (base < a)
            return Constness::NotConstant;
        if (which == VfoldAlignIsAligned) {
            v = ConstantValue();
            v.kind = ConstantValue::Kind::Integer;
            v.integer = 1;
            return Constness::Constant;
        }
        v = x[0];
        return Constness::Constant;
    }
    if (pointer && x[0].kind == ConstantValue::Kind::Pointer && x[0].count) {
        uint64_t offset = 0, step = 0;
        Optional<sema::Variable> e =
            pointed_variable(state, x[0], offset, step);
        if (!e) {
            if (!(x[0].first & element_place) &&
                x[0].first < state.objects.size() &&
                state.objects[x[0].first].value.kind ==
                    ConstantValue::Kind::Array) {
                uint64_t base =
                    alignment_of_type(type_table[t.unqualified()].operand);
                if (!base)
                    base = 1;
                if (base < a)
                    return Constness::NotConstant;
                if (which == VfoldAlignIsAligned) {
                    v = ConstantValue();
                    v.kind = ConstantValue::Kind::Integer;
                    v.integer = 1;
                    return Constness::Constant;
                }
                v = x[0];
                return Constness::Constant;
            }
            return Constness::Unknown;
        }
        /* the variable's alignment: its alignment-specifier's or its
           type's; [impl.clang] x86-64 aligns an array of 16 bytes or more
           to 16 (the target's large array alignment, which clang's
           declaration alignment takes) */
        QualifiedType whole = entity_table[e].type;
        uint64_t base = alignment_of_type(whole);
        base = std::max<uint64_t>(entity_table[e].details().alignment, base);
        if (type_table[whole.unqualified()].kind == Type::Kind::Array &&
            x86_64_target() && size_of_type(whole) >= 16 && base < 16)
            base = 16;
        if (!base)
            return Constness::Unknown;
        /* the alignment the pointer has at its offset */
        uint64_t known = base;
        if (offset && (offset & (0 - offset)) < known)
            known = offset & (0 - offset);
        v = ConstantValue();
        v.kind = ConstantValue::Kind::Integer;
        if (which == VfoldAlignIsAligned) {
            if (known < a && base < a)
                return Constness::NotConstant;
            v.integer = known >= a;
            return Constness::Constant;
        }
        if (known >= a) {
            v = x[0];
            return Constness::Constant;
        }
        if (base < a)
            return Constness::NotConstant;
        auto mask = static_cast<uint64_t>(a - 1);
        uint64_t aligned = offset & ~mask;
        if (which == VfoldAlignUp)
            aligned = (offset + mask) & ~mask;
        common::Int128 moved = static_cast<common::Int128>(aligned) -
                               static_cast<common::Int128>(offset);
        if (moved % static_cast<common::Int128>(step))
            return Constness::Unknown;
        return offset_pointer(x[0], moved / static_cast<common::Int128>(step),
                              v);
    }
    /* (a null pointer is the integer 0) */
    if (pointer && x[0].kind == ConstantValue::Kind::Pointer) {
        if (which == VfoldAlignIsAligned) {
            v = ConstantValue();
            v.kind = ConstantValue::Kind::Integer;
            v.integer = 1;
        } else {
            v = x[0];
        }
        return Constness::Constant;
    }
    if (pointer || x[0].kind != ConstantValue::Kind::Integer)
        return Constness::Unknown;
    common::UInt128 r = 0;
    if (!vfold_align_integer(which, x[0].integer, a, width, &r))
        return Constness::Unknown;
    v = ConstantValue();
    v.kind = ConstantValue::Kind::Integer;
    v.integer =
        evaluated_integer(tokens.files.behavior, fundamental_of(call.type), r);
    return Constness::Constant;
}

/* the size in bytes of a lock-free query where clang's answer is the
   same as the lowering's: 1, 2, 4 and 8 are lock-free, a size above 16 or
   not a power of two is not; 0 and 16 (clang: lock-free on aarch64, the C
   front end's lowering: libatomic) are left undecided */
static bool lock_free_decided(common::UInt128 size, bool &free)
{
    free = size == 1 || size == 2 || size == 4 || size == 8;
    if (free)
        return true;
    return size != 0 && size != 16;
}

/*
 * [ext:gnu_library_builtins] clang's int __builtin_constant_p(expr) (the
 * operand unevaluated), bool __atomic_always_lock_free(size_t, void *),
 * bool __atomic_is_lock_free(size_t, volatile void *) and
 * bool __c11_atomic_is_lock_free(size_t) (GCC manual 6.56, clang's
 * Builtins.td).  Operands are arithmetic, enumeration, pointer or
 * std::nullptr_t; the size of a lock-free query that is a constant 0 or 16
 * is not supported (lock_free_decided).
 */
AnalysisResult SemanticAnalysis::query_builtin_result(
    SyntaxRef n, sema::Function called, int which,
    const OwnedArray<SemanticIndex> &nodes, QualifiedType &result)
{
    size_t expected = 2;
    if (which == 1 || which == 4)
        expected = 1;
    if (nodes.size() != expected)
        return ill_formed(n, "a builtin takes the arguments its form does",
                          "ext.gnu");
    for (auto node : nodes) {
        QualifiedType t = semantics[node].type;
        FundamentalType f = fundamental_of(t);
        if (!is_pointer(t) &&
            type_table[t.unqualified()].kind != Type::Kind::Enumeration &&
            (f == FundamentalType::None || f == FundamentalType::Void))
            return not_supported_builtin(
                n, "ext.gnu", called,
                "of an operand that is not an arithmetic, enumeration or "
                "pointer value");
    }
    if (which == 1) {
        result = QualifiedType::make(
            type_table.fundamental(FundamentalType::Int), cv_none);
        return AnalysisResult::WellFormed;
    }
    FundamentalType f = fundamental_of(semantics[nodes[0]].type);
    if (!fundamental_type_is_integral(f) && f != FundamentalType::None)
        return not_supported_builtin(n, "ext.gnu", called,
                                     "with a size that is not an integer");
    if (nodes.size() == 2 && !is_pointer(semantics[nodes[1]].type) &&
        fundamental_of(semantics[nodes[1]].type) !=
            FundamentalType::StdNullptrT &&
        !fundamental_type_is_integral(fundamental_of(semantics[nodes[1]].type)))
        return not_supported_builtin(
            n, "ext.gnu", called,
            "with a pointer argument that is not a pointer or null");
    ConstantValue v;
    bool constant = false;
    VTRY(r, evaluate_constant(n, nodes[0], v, constant));
    if (constant && v.kind == ConstantValue::Kind::Integer) {
        bool free = false;
        if (!lock_free_decided(v.integer, free))
            return not_supported_builtin(
                n, "ext.gnu", called,
                "with a constant size of 0 or 16, which clang and vcc answer "
                "differently");
    } else if (which == 2) {
        return not_supported_builtin(n, "ext.gnu", called,
                                     "with a size that is not a constant");
    }
    result = QualifiedType::make(type_table.fundamental(FundamentalType::Bool),
                                 cv_none);
    return AnalysisResult::WellFormed;
}

Constness SemanticAnalysis::evaluate_floating_builtin(ConstantEvaluation &state,
                                                      sema::Function builtin,
                                                      const SemanticNode &call,
                                                      ConstantValue &v)
{
    size_t length = 0;
    const char *name = tokens.files.identifiers.spelling(
        entity_table[builtin].name - 1, &length);
    FloatingBuiltin kind = floating_builtin_kind(name, length);
    auto invocation = call.as<SemanticNode::Kind::Call>();
    if (kind == FloatingBuiltin::InfinitySign ||
        kind == FloatingBuiltin::IsSignaling) {
        ConstantValue argument;
        Constness r = evaluate_node(
            state, semantics.nodes(invocation.arguments_first())[0], argument);
        if (r != Constness::Constant)
            return r;
        /* the value as binary128 bits: a signaling NaN has the top bit of
           its fraction clear */
        common::UInt128 bits = 0;
        if (argument.kind == ConstantValue::Kind::Floating)
            bits = floating_value_bits(argument.floating);
        else if (argument.kind == ConstantValue::Kind::LongDouble)
            bits = argument.integer;
        else
            return Constness::Unknown;
        const common::UInt128 positive_infinity =
            static_cast<common::UInt128>(0x7fff) << 112;
        v = ConstantValue();
        v.kind = ConstantValue::Kind::Integer;
        if (kind == FloatingBuiltin::IsSignaling)
            v.integer = common::softfloat_is_nan(bits) && !((bits >> 111) & 1);
        else if (bits == positive_infinity)
            v.integer = 1;
        else if (bits ==
                 (positive_infinity | static_cast<common::UInt128>(1) << 127))
            v.integer = static_cast<common::UInt128>(-1);
        return Constness::Constant;
    }
    double number = std::numeric_limits<double>::infinity();
    if (invocation.arguments_count()) {
        const SemanticNode &argument =
            semantics[semantics.nodes(invocation.arguments_first())[0]];
        if (argument.kind != SemanticNode::Kind::Conversion ||
            argument.conversion() != ConversionKind::ArrayToPointer)
            return Constness::Unknown;
        const SemanticNode &literal =
            semantics[argument.as<SemanticNode::Kind::Conversion>().operand()];
        if (literal.kind != SemanticNode::Kind::StringLiteral)
            return Constness::Unknown;
        OwnedBuffer payload;
        gnu_asm_string_value(tokens, literal.at, payload);
        int precision = 52;
        if (fundamental_of(call.type) == FundamentalType::Float)
            precision = 23;
        bool signaling = kind == FloatingBuiltin::SignalingNan;
        common::UInt128 bits = 0;
        if (!common::softfloat_nan_payload(payload.data(), precision, signaling,
                                           &bits))
            return Constness::Unknown;
        /* Constexpr evaluation holds float values as doubles. Preserve
           the NaN payload in the high fraction bits of that double. */
        number = floating_value(common::softfloat_nan_storage(bits, 52, 11));
    }
    v = ConstantValue();
    v.kind = ConstantValue::Kind::Floating;
    v.floating = number;
    return Constness::Constant;
}

/* the value of a query when its operands are constants: __builtin_constant_p
   of an arithmetic constant is 1 (an operand that is not one is left
   undecided: pointers and non-constants are not modelled); a lock-free
   query of a constant size with a null pointer, whose alignment is then
   no limit */
Constness SemanticAnalysis::evaluate_query_builtin(ConstantEvaluation &state,
                                                   int which,
                                                   const SemanticNode &call,
                                                   ConstantValue &v)
{
    auto invocation = call.as<SemanticNode::Kind::Call>();
    NodeList items = semantics.nodes(invocation.arguments_first());
    ConstantValue x;
    /* clang evaluates __builtin_constant_p's operand speculatively: only
       state made within it may be modified (place_read_only) */
    uint32_t outer_objects = state.speculative_objects;
    uint32_t outer_elements = state.speculative_elements;
    if (which == 1) {
        state.speculative_objects = state.objects.size();
        state.speculative_elements = state.elements.size();
    }
    size_t destructions = state.destructions.size();
    /* (clang folds the operand: a pointer converted to an integer is
       kept, ((void)(intptr_t)&t, t)) */
    auto outer_folding = state.folding;
    if (which == 1)
        state.folding = true;
    Constness c = evaluate_node(state, items[0], x);
    state.folding = outer_folding;
    /* (its temporaries' destructors run within it: a destructor that is
       not constexpr makes it 0, as clang's evaluation of the operand) */
    if (which == 1 && c == Constness::Constant &&
        (x.kind == ConstantValue::Kind::Integer ||
         x.kind == ConstantValue::Kind::Floating))
        c = end_full_expression(state, destructions, c, x);
    state.speculative_objects = outer_objects;
    state.speculative_elements = outer_elements;
    /* [ext:gnu_library_builtins] __builtin_constant_p of an operand whose
       evaluation is not a constant expression (the read of a member of a
       union that is not active, which libc++'s std::string asks to tell
       the active one; a modification of state made before it; an
       arithmetic operand's call of a function that is not constexpr) is 0,
       in a constant evaluation too ([class.union]/2; a pointer operand
       clang folds as it does, (int *)123 is 1, not decided here) */
    FundamentalType operand = fundamental_of(semantics[items[0]].type);
    bool arithmetic = operand != FundamentalType::None ||
                      enumeration_of(semantics[items[0]].type);
    if (which == 1 && c == Constness::NotConstant && !state.potential &&
        (arithmetic || evaluation_read_inactive_member() ||
         evaluation_modified_outside_object())) {
        v = ConstantValue();
        v.kind = ConstantValue::Kind::Integer;
        v.integer = 0;
        return Constness::Constant;
    }
    if (c != Constness::Constant)
        return Constness::Unknown;
    if (which == 1) {
        /* [impl.clang] a pointer is constant when it is null, the start
           of a string literal or a std::type_info object (as GCC), another
           address not (&x: 0) */
        bool constant_pointer = false;
        if (x.kind == ConstantValue::Kind::Pointer) {
            constant_pointer = !x.count || (x.literal && !x.offset);
            if (x.count && !(x.first & element_place) &&
                x.first < state.objects.size() &&
                state.objects[x.first].entity &&
                entity_table[state.objects[x.first].entity]
                    .details()
                    .typeinfo_of)
                constant_pointer = true;
        } else if (x.kind != ConstantValue::Kind::Integer &&
                   x.kind != ConstantValue::Kind::Floating) {
            return Constness::Unknown;
        }
        v = ConstantValue();
        v.kind = ConstantValue::Kind::Integer;
        v.integer = 1;
        if (x.kind == ConstantValue::Kind::Pointer && !constant_pointer)
            v.integer = 0;
        return Constness::Constant;
    }
    bool free = false;
    if (x.kind != ConstantValue::Kind::Integer ||
        !lock_free_decided(x.integer, free))
        return Constness::Unknown;
    /* clang folds __c11_atomic_is_lock_free of the sizes that are */
    if (which == 4 && !free)
        return Constness::Unknown;
    if (invocation.arguments_count() == 2) {
        ConstantValue p;
        /* nullptr: a constant of type std::nullptr_t, no value of its own
           (evaluate_node does not model it) */
        const SemanticNode &pointer = semantics[items[1]];
        if (pointer.kind == SemanticNode::Kind::Constant &&
            fundamental_of(pointer.type) == FundamentalType::StdNullptrT) {
            p.kind = ConstantValue::Kind::Pointer;
            c = Constness::Constant;
        } else {
            c = evaluate_node(state, items[1], p);
        }
        bool null =
            (p.kind == ConstantValue::Kind::Integer && p.integer == 0) ||
            (p.kind == ConstantValue::Kind::Pointer && !p.designator &&
             p.offset == 0);
        if (c != Constness::Constant || !null)
            return Constness::Unknown;
    }
    v = ConstantValue();
    v.kind = ConstantValue::Kind::Integer;
    v.integer = free;
    return Constness::Constant;
}

int SemanticAnalysis::bit_count_builtin(sema::Function e) const
{
    if (!entity_table[e].details().gnu_builtin_row)
        return 0;
    const GnuBuiltin &row =
        gnu_builtin_at(entity_table[e].details().gnu_builtin_row);
    if (row.form != BuiltinForm::BitCount)
        return 0;
    return row.which;
}

/* clang's __builtin_popcountg(x), __builtin_clzg(x[, fallback]) and
   __builtin_ctzg(x[, fallback]) (Sema's BuiltinPopcountg and the like): "1st
   argument must be a scalar unsigned integer type", and the fallback "must
   have type int after integer promotion" */
AnalysisResult
SemanticAnalysis::bit_count_arguments(SyntaxRef n, sema::Function called,
                                      const OwnedArray<SemanticIndex> &nodes)
{
    int which = bit_count_builtin(function_of(called));
    size_t most = 2;
    if (which == 1 || which >= 4)
        most = 1;
    if (nodes.empty() || nodes.size() > most)
        return ill_formed(n,
                          "a bit count takes the value to count and, for "
                          "clzg and ctzg, a fallback",
                          "ext.gnu");
    QualifiedType first = semantics[nodes[0]].type;
    const struct Type &fr = type_table[first.unqualified()];
    if (fr.kind == Type::Kind::BitInt) {
        if (fr.fundamental != FundamentalType::UnsignedInt)
            return ill_formed(n,
                              "1st argument must be a scalar unsigned integer "
                              "type",
                              "ext.gnu");
    } else {
        FundamentalType f = fundamental_of(first);
        if (f == FundamentalType::None)
            return not_supported_builtin(
                n, "ext.gnu", called, "of an operand that is not an integer");
        if (!fundamental_type_is_integral(f) ||
            fundamental_type_is_signed(tokens.files.behavior, f))
            return ill_formed(n,
                              "1st argument must be a scalar unsigned integer "
                              "type",
                              "ext.gnu");
    }
    if (nodes.size() == 2) {
        FundamentalType g = fundamental_of(semantics[nodes[1]].type);
        if (g == FundamentalType::None)
            return not_supported_builtin(
                n, "ext.gnu", called, "with a fallback that is not an integer");
        if (!fundamental_type_is_integral(g) ||
            fundamental_type_width(tokens.files.behavior, g) >
                fundamental_type_width(tokens.files.behavior,
                                       FundamentalType::Int))
            return ill_formed(n,
                              "2nd argument must have type int after "
                              "integer promotion",
                              "ext.gnu");
    }
    return AnalysisResult::WellFormed;
}

/* the count of the value of the first argument, an unsigned integer of
   its type's width; for zero the fallback, or no constant (clang: "the
   operand is zero") when there is none */
Constness SemanticAnalysis::evaluate_bit_count(ConstantEvaluation &state,
                                               int which,
                                               const SemanticNode &call,
                                               ConstantValue &v)
{
    auto invocation = call.as<SemanticNode::Kind::Call>();
    NodeList items = semantics.nodes(invocation.arguments_first());
    ConstantValue x;
    Constness c = evaluate_node(state, items[0], x);
    if (c == Constness::Constant && x.kind != ConstantValue::Kind::Integer)
        return Constness::Unknown;
    if (c != Constness::Constant)
        return c;
    const struct Type &arg_t =
        type_table[semantics[items[0]].type.unqualified()];
    unsigned width = 0;
    if (arg_t.kind == Type::Kind::BitInt) {
        if (!arg_t.bound || arg_t.bound > 128)
            return Constness::Unknown;
        width = static_cast<unsigned>(arg_t.bound);
    } else {
        width = fundamental_type_width(
            tokens.files.behavior, fundamental_of(semantics[items[0]].type));
    }
    common::UInt128 bits = vfold_mask(x.integer, width);
    /* C23's stdc_trailing_zeros of 0 is the width; the g forms take the
       fallback */
    if (bits == 0 && which == 5) {
        v = ConstantValue();
        v.kind = ConstantValue::Kind::Integer;
        v.integer = width;
        return Constness::Constant;
    }
    if (bits == 0 && which != 1 && which != 4) {
        if (invocation.arguments_count() < 2)
            return Constness::NotConstant;
        return evaluate_node(state, items[1], v);
    }
    int operation = VfoldPopcount;
    if (which == 2)
        operation = VfoldClz;
    else if (which == 3 || which == 5)
        operation = VfoldCtz;
    common::UInt128 count = 0;
    if (!vfold_integer(operation, bits, width, &count))
        return Constness::NotConstant;
    v = ConstantValue();
    v.kind = ConstantValue::Kind::Integer;
    v.integer = count;
    return Constness::Constant;
}

/* the value of __builtin_bswapg's argument with its bytes reversed, as the
   argument's type */
Constness SemanticAnalysis::evaluate_bswap(ConstantEvaluation &state,
                                           const SemanticNode &call,
                                           ConstantValue &v)
{
    ConstantValue x;
    auto invocation = call.as<SemanticNode::Kind::Call>();
    Constness c = evaluate_node(
        state, semantics.nodes(invocation.arguments_first())[0], x);
    if (c != Constness::Constant)
        return c;
    if (x.kind != ConstantValue::Kind::Integer)
        return Constness::Unknown;
    const struct Type &written = type_table[call.type.unqualified()];
    bool bit_int = written.kind == Type::Kind::BitInt;
    FundamentalType f = fundamental_of(call.type);
    if (written.kind == Type::Kind::Enumeration)
        f = as_enumeration(declared_or_none(written.entity))
                ->properties()
                .underlying;
    unsigned width = 0;
    if (bit_int)
        width = static_cast<unsigned>(written.bound);
    else
        width = fundamental_type_width(tokens.files.behavior, f);
    if (f == FundamentalType::Bool)
        width = 8;
    common::UInt128 bits = x.integer, swapped = 0;
    for (unsigned i = 0; i < width / 8; i++) {
        swapped = (swapped << 8) | (bits & 0xff);
        bits >>= 8;
    }
    v = ConstantValue();
    v.kind = ConstantValue::Kind::Integer;
    if (!bit_int)
        v.integer = evaluated_integer(tokens.files.behavior, f, swapped);
    else if (written.fundamental != FundamentalType::UnsignedInt &&
             width < 128 && ((swapped >> (width - 1)) & 1))
        /* a signed _BitInt: its sign carried up */
        v.integer = swapped | (~common::UInt128{0} << width);
    else
        v.integer = swapped;
    return Constness::Constant;
}

/* clang's T *__builtin_addressof(T &) (Builtins.td, custom type checking):
   [specialized.addressof]/1's std::addressof, "the actual address of the
   object or function referenced by r, even in the presence of an
   overloaded operator&"; a call of the name unqualified lookup finds
   nothing for, with one argument */
bool SemanticAnalysis::builtin_addressof_call(SyntaxRef n)
{
    if (n.size() != 4 || !first_element(n.elements()).is_identifier() ||
        first_element(n.elements(2)).is(SyntaxKind::InitializerList) ||
        !tokens.files.behavior.has(Extension::GnuLibraryBuiltins))
        return false;
    static constexpr char spelled[] = "__builtin_addressof";
    uint32_t name = tokens.identifier(first_element(n.elements()).token());
    if (name !=
        tokens.files.identifiers.intern(spelled, sizeof spelled - 1) + 1)
        return false;
    LookupResult x = lookup_unqualified(name, LookupFilter::Any);
    return !x.entity && !x.unknown && !x.ambiguous;
}

/* the built-in & of [expr.unary.op]/3.2 on the lvalue operand: a prvalue
   "pointer to T" (cv kept), constant where &x is ([expr.const]/11) */
AnalysisResult SemanticAnalysis::builtin_addressof(SyntaxRef n,
                                                   ExpressionMeaning &m)
{
    SyntaxElement operand = first_element(n.elements(2));
    atomic_object_operand = true;
    VTRY(r, expression(operand, m));
    if (m.category != ValueCategory::Lvalue)
        return ill_formed(n,
                          "the operand of __builtin_addressof shall be an "
                          "lvalue",
                          "specialized.addressof");
    /* [over.over]/1: a template-id names the set of the function template's
       specializations, an overload set that nothing resolves for a
       parameter of type T &: [impl.clang] clang rejects it ("reference to
       overloaded function could not be resolved") */
    SyntaxElement named = operand;
    while (named.is(SyntaxKind::PrimaryExpression) && named.size() == 3 &&
           first_element(named.elements())
               .is(PreprocessingOpOrPunc::LeftParenthesis))
        named = first_element(named.elements(1));
    /* (not in a specialization's definition: clang's instantiation of the
       call finds the one function the arguments name, [impl.clang]; nor
       with a dependent type) */
    if (named.is(SyntaxKind::SimpleTemplateId) && !instantiating &&
        !instantiation_depth && !depends_on_template_parameter(m.type) &&
        type_table[m.type.unqualified()].kind == Type::Kind::Function)
        return ill_formed(n,
                          "reference to overloaded function could not be "
                          "resolved",
                          "over.over");
    if (m.bit_field_width)
        return address_of_bit_field(n.first_token());
    address_of_glvalue(n.first_token(), m);
    return AnalysisResult::WellFormed;
}

/* the type-generic vector builtins that are x86-64 stencils in the C front
   end (cc_x86_generic_build): kinds 15 and up, in this order */
static const auto x86_generic_builtins = std::to_array<const char *const>({
    "__builtin_elementwise_fma",
    "__builtin_elementwise_sqrt",
    "__builtin_elementwise_fshl",
    "__builtin_elementwise_fshr",
    "__builtin_elementwise_popcount",
    "__builtin_elementwise_bitreverse",
    "__builtin_elementwise_clzg",
    "__builtin_elementwise_ctzg",
    "__builtin_reduce_mul",
    "__builtin_elementwise_min",
    "__builtin_elementwise_max",
});

const char *SemanticAnalysis::x86_generic_builtin(uint8_t kind)
{
    return x86_generic_builtins[kind - 15];
}

/* the operands of one of them: of one type; the result's is the first's, a
   reduction's its element's */
AnalysisResult
SemanticAnalysis::x86_generic_call(SyntaxRef n,
                                   const OwnedArray<SyntaxElement> &clauses,
                                   uint8_t kind, ExpressionMeaning &m)
{
    OwnedArray<SemanticIndex> operands;
    QualifiedType first;
    AnalysisResult r = AnalysisResult::WellFormed;
    /* (__builtin_elementwise_sqrt, kind 16, takes one) */
    if (clauses.empty() || clauses.size() > 3 ||
        (kind == 16 && clauses.size() != 1))
        return ill_formed(n, "wrong number of arguments to the builtin",
                          "ext.clang");
    for (size_t i = 0; i < clauses.size(); i++) {
        ExpressionMeaning a;
        VTRY_SET(r, expression(clauses[i], a));
        VTRY_SET(r, operand_value(n, a));
        if (!i)
            first = QualifiedType::make(a.type.unqualified(), cv_none);
        else if (a.type.unqualified() != first.unqualified())
            return ill_formed(n, "the operands shall be of one type",
                              "ext.clang");
        operands.append(a.node);
    }
    const struct Type t = type_table[first.unqualified()];
    m = ExpressionMeaning();
    m.type = first;
    if (kind == 15 + 8 && is_vector_kind(t.kind))
        m.type = QualifiedType::make(t.operand.unqualified(), cv_none);
    m.category = ValueCategory::Prvalue;
    m.evaluation = Constness::NotConstant;
    m.beyond_integral_constant = true;
    m.node = expression_node(SemanticNode::Kind::VectorShuffle, m,
                             n.first_token(), operands[0], operands[0], kind);
    semantics.set_list(m.node, {operands.data(), operands.size()});
    return AnalysisResult::WellFormed;
}

/* which of clang's vector builtins that nothing declares a name is: 1
   __builtin_shufflevector, 2 and 3 __builtin_elementwise_min and _max */
int SemanticAnalysis::vector_builtin_kind(uint32_t name)
{
    while (vector_builtin_kinds.size() <= name)
        vector_builtin_kinds.append(0);
    if (!vector_builtin_kinds[name])
        vector_builtin_kinds[name] =
            static_cast<int8_t>(vector_builtin_kind_of(name) + 1);
    return vector_builtin_kinds[name] - 1;
}

int SemanticAnalysis::vector_builtin_kind_of(uint32_t name)
{
    static constexpr char shuffle[] = "__builtin_shufflevector";
    static constexpr char minimum[] = "__builtin_elementwise_min";
    static constexpr char maximum[] = "__builtin_elementwise_max";
    static constexpr char add_sat[] = "__builtin_elementwise_add_sat";
    static constexpr char sub_sat[] = "__builtin_elementwise_sub_sat";
    static constexpr char store[] = "__builtin_nontemporal_store";
    static constexpr char load[] = "__builtin_nontemporal_load";
    static constexpr char abs[] = "__builtin_elementwise_abs";
    static constexpr char red_add[] = "__builtin_reduce_add";
    static constexpr char red_max[] = "__builtin_reduce_max";
    static constexpr char red_min[] = "__builtin_reduce_min";
    static constexpr char red_and[] = "__builtin_reduce_and";
    static constexpr char red_or[] = "__builtin_reduce_or";
    static constexpr char red_xor[] = "__builtin_reduce_xor";
    if (name ==
        tokens.files.identifiers.intern(shuffle, sizeof shuffle - 1) + 1)
        return 1;
    if (name ==
        tokens.files.identifiers.intern(minimum, sizeof minimum - 1) + 1)
        return 2;
    if (name ==
        tokens.files.identifiers.intern(maximum, sizeof maximum - 1) + 1)
        return 3;
    if (name ==
        tokens.files.identifiers.intern(add_sat, sizeof add_sat - 1) + 1)
        return 4;
    if (name ==
        tokens.files.identifiers.intern(sub_sat, sizeof sub_sat - 1) + 1)
        return 5;
    if (name == tokens.files.identifiers.intern(store, sizeof store - 1) + 1)
        return 6;
    if (name == tokens.files.identifiers.intern(load, sizeof load - 1) + 1)
        return 7;
    if (name == tokens.files.identifiers.intern(abs, sizeof abs - 1) + 1)
        return 8;
    if (name ==
        tokens.files.identifiers.intern(red_add, sizeof red_add - 1) + 1)
        return 9;
    if (name ==
        tokens.files.identifiers.intern(red_max, sizeof red_max - 1) + 1)
        return 10;
    if (name ==
        tokens.files.identifiers.intern(red_min, sizeof red_min - 1) + 1)
        return 11;
    if (name ==
        tokens.files.identifiers.intern(red_and, sizeof red_and - 1) + 1)
        return 12;
    if (name == tokens.files.identifiers.intern(red_or, sizeof red_or - 1) + 1)
        return 13;
    if (name ==
        tokens.files.identifiers.intern(red_xor, sizeof red_xor - 1) + 1)
        return 14;
    /* (min and max are kinds 2 and 3 until the operands' type is known) */
    for (int i = 0; i < 9; i++) {
        const char *s = x86_generic_builtins[static_cast<size_t>(i)];
        if (name == tokens.files.identifiers.intern(s, strlen(s)) + 1)
            return 15 + i;
    }
    static constexpr char any[] = "__builtin_nondeterministic_value";
    if (name == tokens.files.identifiers.intern(any, sizeof any - 1) + 1)
        return 26;
    return 0;
}

/* clang's __builtin_nontemporal_store(value, pointer) and
   __builtin_nontemporal_load(pointer): the store and the load through the
   pointer, which only differ in the cache hint the code does not give */
AnalysisResult
SemanticAnalysis::nontemporal_access(SyntaxRef n,
                                     const OwnedArray<SyntaxElement> &clauses,
                                     bool store, ExpressionMeaning &m)
{
    size_t arguments = 1, pointer_at = 0;
    if (store) {
        arguments = 2;
        pointer_at = 1;
    }
    if (clauses.size() != arguments)
        return ill_formed(n, "wrong number of arguments to the builtin",
                          "ext.clang");
    TokenIndex at = n.first_token();
    ExpressionMeaning pointer;
    VTRY(r, expression(clauses[pointer_at], pointer));
    VTRY_SET(r, operand_value(n, pointer));
    if (!is_object_pointer(pointer.type))
        return not_supported_because(
            n, "ext.clang",
            "a nontemporal builtin whose address is not an object pointer");
    VTRY_SET(r, indirection_of(n, at, clauses[pointer_at], pointer));
    if (!store) {
        m = pointer;
        return operand_value(n, m);
    }
    ExpressionMeaning value;
    VTRY_SET(r, expression(clauses[0], value));
    return assignment_of(n, at, PreprocessingOpOrPunc::Equal, clauses[1],
                         clauses[0], pointer, value, m);
}

/* [ext:gnu_vector_size] clang's __builtin_shufflevector(a, b, i...): a call
   of that name with nothing declared by it (the C front end's builtin) */
bool SemanticAnalysis::builtin_shufflevector_call(SyntaxRef n)
{
    if (n.size() != 4 || !first_element(n.elements()).is_identifier() ||
        !tokens.files.behavior.has(Extension::GnuLibraryBuiltins))
        return false;
    uint32_t name = tokens.identifier(first_element(n.elements()).token());
    int kind = vector_builtin_kind(name);
    if (kind == 0)
        return false;
    if (kind < 7 &&
        !first_element(n.elements(2)).is(SyntaxKind::InitializerList))
        return false;
    LookupResult x = lookup_unqualified(name, LookupFilter::Any);
    return !x.entity && !x.unknown && !x.ambiguous;
}

/* the lanes of the two vectors of one type, as many as there are indices
   (constants in [-1, 2N), -1 any lane): a prvalue vector of the same
   element type; the count a power of two within 64 bytes, as C's front end
   takes it */
AnalysisResult SemanticAnalysis::builtin_shufflevector(SyntaxRef n,
                                                       ExpressionMeaning &m)
{
    OwnedArray<SyntaxElement> clauses;
    AnalysisResult r = AnalysisResult::WellFormed;
    int kind = vector_builtin_kind(
        tokens.identifier(first_element(n.elements()).token()));
    /* [temp.variadic]/7: __builtin_shufflevector's indices may be a pack
       expansion (a, b, I...) */
    OwnedArray<uint32_t> index_packs;
    Optional<OwnedArray<uint32_t> &> index_expansions;
    if (kind == 1)
        index_expansions = index_packs;
    if (first_element(n.elements(2)).is(SyntaxKind::InitializerList)) {
        VTRY_SET(r, list_clauses(first_element(n.elements(2)), clauses,
                                 index_expansions));
    } else {
        clauses.append(first_element(n.elements(2)));
    }
    if (kind == 26) {
        /* any value of the operand's type: its own */
        if (clauses.size() != 1)
            return ill_formed(n, "wrong number of arguments to the builtin",
                              "ext.clang");
        VTRY_SET(r, expression(clauses[0], m));
        return operand_value(n, m);
    }
    if (kind >= 15)
        return x86_generic_call(n, clauses, static_cast<uint8_t>(kind), m);
    if (kind >= 9) {
        if (clauses.size() != 1)
            return ill_formed(n, "wrong number of arguments to the builtin",
                              "ext.clang");
        ExpressionMeaning a;
        VTRY_SET(r, expression(clauses[0], a));
        VTRY_SET(r, operand_value(n, a));
        const struct Type t = type_table[a.type.unqualified()];
        if (!is_vector_kind(t.kind) || !is_integral(t.operand))
            return ill_formed(n, "argument must be an integer vector",
                              "ext.clang");
        m = ExpressionMeaning();
        m.type = QualifiedType::make(t.operand.unqualified(), cv_none);
        m.category = ValueCategory::Prvalue;
        m.evaluation = Constness::NotConstant;
        m.beyond_integral_constant = true;
        m.node = expression_node(SemanticNode::Kind::VectorShuffle, m,
                                 n.first_token(), a.node, a.node,
                                 static_cast<uint8_t>(kind));
        return AnalysisResult::WellFormed;
    }
    if (kind == 8) {
        if (clauses.size() != 1)
            return ill_formed(n, "wrong number of arguments to the builtin",
                              "ext.clang");
        ExpressionMeaning a;
        VTRY_SET(r, expression(clauses[0], a));
        VTRY_SET(r, operand_value(n, a));
        const struct Type t = type_table[a.type.unqualified()];
        QualifiedType et = a.type;
        if (is_vector_kind(t.kind))
            et = t.operand;
        FundamentalType f = fundamental_of(et);
        if (!is_floating(et) &&
            !(is_integral(et) && f != FundamentalType::Bool &&
              fundamental_type_is_signed(tokens.files.behavior, f)))
            return ill_formed(n,
                              "argument to '__builtin_elementwise_abs' must be "
                              "a scalar or vector of signed integer or "
                              "floating-point type",
                              "ext.clang");
        m = ExpressionMeaning();
        m.type = QualifiedType::make(a.type.unqualified(), cv_none);
        m.category = ValueCategory::Prvalue;
        m.evaluation = Constness::NotConstant;
        m.beyond_integral_constant = true;
        m.node = expression_node(SemanticNode::Kind::VectorShuffle, m,
                                 n.first_token(), a.node, a.node,
                                 static_cast<uint8_t>(kind));
        return AnalysisResult::WellFormed;
    }
    if (kind >= 6)
        return nontemporal_access(n, clauses, kind == 6, m);
    if (kind != 1 && clauses.size() != 2)
        return ill_formed(n, "this builtin takes two vectors", "ext.gnu");
    if (clauses.size() < 2 && kind == 1)
        return ill_formed(n,
                          "__builtin_shufflevector takes two vectors and the "
                          "lane indices",
                          "ext.gnu");
    if (clauses.size() == 2 && kind == 1) {
        /* the two-operand form: the second vector is a mask of integer
           lanes, one per lane of the first; not lowered */
        ExpressionMeaning value, mask;
        VTRY_SET(r, expression(clauses[0], value));
        VTRY_SET(r, expression(clauses[1], mask));
        VTRY_SET(r, operand_value(n, value));
        VTRY_SET(r, operand_value(n, mask));
        const struct Type &from = type_table[value.type.unqualified()];
        const struct Type &by = type_table[mask.type.unqualified()];
        if (!is_vector_kind(from.kind) || !is_vector_kind(by.kind) ||
            !is_integral(by.operand) || from.bound != by.bound)
            return ill_formed(n,
                              "__builtin_shufflevector's mask shall be a "
                              "vector of as many integers as the first "
                              "operand has lanes",
                              "ext.gnu");
        return not_supported_because(
            n, "ext.gnu", "__builtin_shufflevector with a mask vector");
    }
    ExpressionMeaning a, b;
    VTRY_SET(r, expression(clauses[0], a));
    VTRY_SET(r, expression(clauses[1], b));
    VTRY_SET(r, operand_value(n, a));
    VTRY_SET(r, operand_value(n, b));
    const struct Type vector = type_table[a.type.unqualified()];
    if ((kind == 2 || kind == 3) && is_floating(a.type))
        return x86_generic_call(n, clauses, static_cast<uint8_t>(kind + 22), m);
    /* [ext:clang_builtin_functions] __builtin_elementwise_min, _max, _add_sat and _sub_sat
       also take two scalars of one integer type */
    const bool scalar_integer = kind != 1 && is_integral(a.type) &&
                                a.type.unqualified() == b.type.unqualified();
    if (scalar_integer) {
        m = ExpressionMeaning();
        m.type = QualifiedType::make(a.type.unqualified(), cv_none);
        m.category = ValueCategory::Prvalue;
        m.evaluation = Constness::NotConstant;
        m.beyond_integral_constant = true;
        m.node = expression_node(SemanticNode::Kind::VectorShuffle, m,
                                 n.first_token(), a.node, b.node,
                                 static_cast<uint8_t>(kind));
        return AnalysisResult::WellFormed;
    }
    if (!is_vector_kind(vector.kind) ||
        a.type.unqualified() != b.type.unqualified())
        return ill_formed(n,
                          "the first two arguments to __builtin_shufflevector "
                          "shall be vectors of the same type",
                          "ext.gnu");
    OwnedArray<SemanticIndex> indices;
    if (kind != 1) {
        /* __builtin_elementwise_min, _max, _add_sat and _sub_sat of
           integer vectors */
        if (!is_integral(vector.operand)) {
            if (kind > 3)
                return not_supported_because(
                    n, "ext.gnu",
                    "a saturating builtin on a vector of non-integer elements");
            return x86_generic_call(n, clauses, static_cast<uint8_t>(kind + 22),
                                    m);
        }
        m = ExpressionMeaning();
        m.type = QualifiedType::make(a.type.unqualified(), cv_none);
        m.category = ValueCategory::Prvalue;
        m.evaluation = Constness::NotConstant;
        m.beyond_integral_constant = true;
        m.node = expression_node(SemanticNode::Kind::VectorShuffle, m,
                                 n.first_token(), a.node, b.node,
                                 static_cast<uint8_t>(kind));
        return AnalysisResult::WellFormed;
    }
    for (size_t i = 2; i < clauses.size(); i++) {
        ExpressionMeaning e;
        Optional<const OwnedArray<uint32_t> &> saved = clause_packs;
        clause_packs = index_packs;
        r = clause_expression(clauses, i, e);
        clause_packs = saved;
        VTRY(checked, r);
        bool constant = false;
        if (!is_integral(e.type))
            return not_supported_because(
                n, "ext.gnu",
                "__builtin_shufflevector with a non-integral index");
        VTRY_SET(r, integral_constant_expression(n, e, constant));
        if (!constant)
            return not_supported_because(
                n, "ext.gnu",
                "__builtin_shufflevector with an index that is not a constant");
        common::Int128 v = integer_value(tokens.files.behavior,
                                         fundamental_of(e.type), e.value);
        if (v < -1 || v >= static_cast<common::Int128>(2 * vector.bound))
            return ill_formed(n,
                              "an index of __builtin_shufflevector shall be "
                              "a constant integer in range",
                              "ext.gnu");
        indices.append(e.node);
    }
    uint64_t lanes = indices.size();
    if (std::popcount(lanes) > 1 || lanes * size_of_type(vector.operand) > 64)
        return not_supported_because(n, "ext.gnu",
                                     "__builtin_shufflevector result of "
                                     "non-power-of-two lanes or over 64 bytes");
    m = ExpressionMeaning();
    m.type = QualifiedType::make(
        type_table.vector_like(vector.kind, vector.operand, lanes), cv_none);
    m.category = ValueCategory::Prvalue;
    m.evaluation = Constness::NotConstant;
    m.beyond_integral_constant = true;
    m.node = expression_node(SemanticNode::Kind::VectorShuffle, m,
                             n.first_token(), a.node, b.node);
    semantics.set_list(m.node, {indices.data(), indices.size()});
    return AnalysisResult::WellFormed;
}

static int complex_builtin_kind(const char *s, size_t len)
{
    if (len == 17 && !memcmp(s, "__builtin_complex", 17))
        return 1;
    if ((len == 15 && !memcmp(s, "__builtin_creal", 15)) ||
        (len == 16 && (!memcmp(s, "__builtin_crealf", 16) ||
                       !memcmp(s, "__builtin_creall", 16))))
        return 2;
    if ((len == 15 && !memcmp(s, "__builtin_cimag", 15)) ||
        (len == 16 && (!memcmp(s, "__builtin_cimagf", 16) ||
                       !memcmp(s, "__builtin_cimagl", 16))))
        return 3;
    if ((len == 14 && !memcmp(s, "__builtin_conj", 14)) ||
        (len == 15 && (!memcmp(s, "__builtin_conjf", 15) ||
                       !memcmp(s, "__builtin_conjl", 15))))
        return 4;
    return 0;
}

bool SemanticAnalysis::builtin_complex_call(SyntaxRef n)
{
    if (n.size() != 4 || !first_element(n.elements()).is_identifier() ||
        !tokens.files.behavior.has(Extension::GnuLibraryBuiltins))
        return false;
    uint32_t name = tokens.identifier(first_element(n.elements()).token());
    size_t len = 0;
    const char *s = tokens.files.identifiers.spelling(name - 1, &len);
    if (!complex_builtin_kind(s, len))
        return false;
    LookupResult x = lookup_unqualified(name, LookupFilter::Any);
    return !x.entity && !x.unknown && !x.ambiguous;
}

AnalysisResult SemanticAnalysis::builtin_complex(SyntaxRef n,
                                                 ExpressionMeaning &m)
{
    uint32_t name = tokens.identifier(first_element(n.elements()).token());
    size_t len = 0;
    const char *s = tokens.files.identifiers.spelling(name - 1, &len);
    int kind = complex_builtin_kind(s, len);
    OwnedArray<SyntaxElement> clauses;
    if (first_element(n.elements(2)).is(SyntaxKind::InitializerList)) {
        VTRY(r, list_clauses(first_element(n.elements(2)), clauses));
    } else {
        clauses.append(first_element(n.elements(2)));
    }
    if (kind == 1) {
        if (clauses.size() != 2)
            return ill_formed(n, "__builtin_complex takes two arguments",
                              "ext.gnu");
        ExpressionMeaning re, im;
        VTRY(r1, expression(clauses[0], re));
        VTRY(r2, expression(clauses[1], im));
        VTRY(r3, operand_value(n, re));
        VTRY(r4, operand_value(n, im));
        if (!is_floating(re.type) ||
            re.type.unqualified() != im.type.unqualified())
            return ill_formed(n,
                              "arguments to __builtin_complex must have the "
                              "same real floating type",
                              "ext.gnu");
        TypeIndex ct = type_table.complex_of(
            QualifiedType::make(re.type.unqualified(), cv_none));
        m = ExpressionMeaning();
        m.type = QualifiedType::make(ct, cv_none);
        m.category = ValueCategory::Prvalue;
        m.evaluation = Constness::Unknown;
        if (re.evaluation == Constness::NotConstant ||
            im.evaluation == Constness::NotConstant)
            m.evaluation = Constness::NotConstant;
        m.beyond_integral_constant = true;
        m.node = expression_node(SemanticNode::Kind::ComplexValue, m,
                                 n.first_token(), re.node, im.node);
        return AnalysisResult::WellFormed;
    }
    if (clauses.size() != 1)
        return ill_formed(n, "wrong number of arguments to the builtin",
                          "ext.gnu");
    ExpressionMeaning arg;
    VTRY(r1, expression(clauses[0], arg));
    VTRY(r2, operand_value(n, arg));
    const struct Type at = type_table[arg.type.unqualified()];
    if (at.kind != Type::Kind::Complex)
        return not_supported_because(
            n, "ext.gnu",
            "a complex part builtin on an operand that is not complex");
    m = ExpressionMeaning();
    if (kind == 4)
        m.type = QualifiedType::make(arg.type.unqualified(), cv_none);
    else
        m.type = QualifiedType::make(at.operand.unqualified(), cv_none);
    m.category = ValueCategory::Prvalue;
    m.evaluation = arg.evaluation;
    m.beyond_integral_constant = true;
    m.node =
        expression_node(SemanticNode::Kind::ComplexPart, m, n.first_token(),
                        arg.node, 0, static_cast<uint8_t>(kind - 2));
    return AnalysisResult::WellFormed;
}

/*
 * [ext.clang] clang's C++ library builtins (Builtins.td, CXX_LIB with
 * namespace std): a specialization of a function template of the namespace
 * std named move, move_if_noexcept, forward, forward_like, as_const,
 * addressof or __addressof, with one parameter (clang: "Unrelated move
 * functions are not the builtin", std::move(T, T))
 */
bool SemanticAnalysis::cxx_library_builtin(sema::FunctionOrVariable f) const
{
    const Entity &x = entity_table[f];
    if (x.kind != Entity::Kind::Function || !x.instantiation)
        return false;
    Optional<sema::Declared> t = specialized_template(f);
    /* (std itself or an inline namespace of it, libc++'s std::__1) */
    sema::Scope around = scope_at(entity_table[t].enclosing);
    while (!around.is_global() && entity_table[around].inline_)
        around = entity_table[around].enclosing;
    if (!scope_at(around).std_namespace())
        return false;
    const struct Type &shape = type_table[x.type.unqualified()];
    if (shape.kind != Type::Kind::Function || shape.parameter_count != 1)
        return false;
    /* std::forward<T &>(an rvalue), the overload of an rvalue reference
       parameter for an lvalue reference: clang calls the function (whose
       definition [forward]/3 has diagnose it) */
    if (named(t.value(), "forward") &&
        type_table[shape.operand.unqualified()].kind ==
            Type::Kind::LvalueReference &&
        type_table[type_table.parameters(x.type.unqualified())[0].unqualified()]
                .kind == Type::Kind::RvalueReference)
        return false;
    static const auto names = std::to_array<const char *const>(
        {"move", "move_if_noexcept", "forward", "forward_like", "as_const",
         "addressof", "__addressof"});
    for (const char *name : names)
        if (named(t.value(), name))
            return true;
    return false;
}

} // namespace cplusplus
