/*
 * source.h: the translation unit as written, read for analysis
 * (doc/PLAN-sema.md, "Context"): where syntax was written, the names its
 * identifiers are uses of, its literals as the lexer classified them.
 * The only place sema reads tokens.
 */
#pragma once

namespace cplusplus::sema
{

/* why a binary operation of two constants has no value */
enum class OperationFault : uint8_t {
    None,
    DivisionByZero,     /* [expr.mul]/4: "If the second operand of / or %
                           is zero the behavior is undefined" */
    Overflow,           /* [expr.pre]/4 */
    ShiftCountNegative, /* [expr.shift]/1: "The behavior is undefined if
                           the right operand is negative, or greater than or
                           equal to the width of the promoted left operand" */
    ShiftCountTooLarge,
    NotModelled, /* an operand wider than the model's 64 bits */
    OutOfRange,  /* [conv.fpint]/1: "The behavior is undefined if the
                    truncated value cannot be represented in the
                    destination type" */
    NotANumber,  /* [expr.pre]/4: a floating-point result "not
                    mathematically defined" (clang: a NaN) */
};

/* [basic.types]/4, [basic.align]/1: an object type's size and alignment in
   bytes on the target */
struct ObjectLayout {
    uint64_t size = 0;
    uint32_t alignment = 1;
};

struct OperationValue {
    ConstantValue value;
    OperationFault fault{};
    /* an Overflow's mathematical value, and a type that holds it */
    ConstantValue exact{};
    FundamentalType exact_type = FundamentalType::Int128;
};

/* constant-arithmetic.h's name of an operator (one that is no comparison) */
common::IntegerOperation integer_operation(BinaryOperator op);
/* the comparison of a relational or equality operator, or none */
Optional<common::Comparison> comparison(BinaryOperator op);

/* [impl.clang]: __builtin_va_list by target: struct __va_list_tag[1]
   (x86-64 System V), struct std::__va_list (AAPCS64) or char *
   (Windows) */
enum class VaListForm : uint8_t { TagArray, Struct, CharPointer };

class SourceReader
{
  public:
    explicit SourceReader(TokenStream &tokens) : tokens(tokens)
    {
    }
    /* [module.import]: the module units whose tokens are among the unit's */
    const ModuleImports &module_imports() const
    {
        return tokens.modules;
    }
    /* where the syntax was written (a node: its first token) */
    /* clang's extension `id` is an error at `at`: no -W option, pragma or
       system header makes it less */
    bool is_error(DiagnosticId id, Location at) const;
    bool is_warning(DiagnosticId id, Location at) const;
    /* what the -W options, -w, -Werror, -pedantic-errors and the pragmas
       before `at` make of a diagnostic */
    DiagnosticSeverity severity(const DiagnosticNature &d, Location at) const;
    /* ... before the unit's first token */
    DiagnosticSeverity severity(const DiagnosticNature &d) const
    {
        if (!severities)
            return DiagnosticSeverity::Ignored;
        return severities->severity_at_token(d, 0);
    }
    bool in_system_header(Location at) const;
    /* the first token of [from, to) that is not of a precompiled header */
    Location behind_precompiled(TokenIndex from, TokenIndex to) const;
    /* SourceFiles::prefix_file of `at` */
    Optional<const char *> prefix_file(TokenIndex at) const;
    void prefix_declared_in_scope(TokenIndex at) const;
    /* SourceFiles::prefix_section of `at` */
    uint64_t prefix_section(TokenIndex at) const;
    /* SourceFiles::prefix_order */
    uint64_t prefix_order(uint64_t section) const;
    /* in the order of the translation unit's tokens */
    static bool is_before(Location a, Location b)
    {
        return a.token < b.token;
    }
    /* [cfenv.syn], [impl.clang]: the rounding mode the pragmas leave at
       `at`; none seen: the default */
    SourceFiles::FloatingRoundingMode rounding_at(Location at) const;
    /* #pragma STDC FP_CONTRACT and its like in effect there */
    SourceFiles::Contraction contraction_at(Location at) const;
    /* [impl.clang]: a -Wthread-safety option */
    bool reads_lock_attributes() const
    {
        return tokens.files.behavior.thread_safety;
    }
    /* [ext:clang_blocks]: -fblocks */
    bool blocks_enabled() const
    {
        return tokens.files.behavior.has(Extension::ClangBlocks);
    }
    /* [ext:clang_objective_c]: the language is Objective-C++ */
    bool has_objective_c() const
    {
        return tokens.files.behavior.has(Extension::ClangObjectiveC);
    }
    /* -fcheck-uninstantiated-templates */
    bool checks_uninstantiated_templates() const
    {
        return tokens.files.behavior.check_uninstantiated_templates;
    }
    /* -fcheck-new */
    bool checks_new() const
    {
        return tokens.files.behavior.new_checked;
    }
    /* -fno-access-control: not */
    bool checks_access() const
    {
        return tokens.files.behavior.access_checked;
    }
    /* -fno-elide-constructors: not */
    bool elides_copies() const
    {
        return tokens.files.behavior.copies_elided;
    }
    /* -fno-threadsafe-statics: not */
    bool statics_thread_safe() const
    {
        return tokens.files.behavior.statics_thread_safe;
    }
    /* -fno-use-cxa-atexit: not */
    bool exit_destructors_by_library() const
    {
        return tokens.files.behavior.exit_destructors_by_library;
    }
    /* -fshort-enums */
    bool short_enumerations() const
    {
        return tokens.files.behavior.short_enumerations;
    }
    /* -fpack-struct=N */
    uint8_t packing() const
    {
        return tokens.files.behavior.packing;
    }
    /* [temp.inst]/16: -ftemplate-depth, how deep instantiations nest */
    uint32_t template_depth() const
    {
        return tokens.files.behavior.template_depth;
    }
    /* [implimits]: -fconstexpr-depth and -fconstexpr-steps (0: no limit) */
    uint32_t constexpr_depth() const
    {
        return tokens.files.behavior.constexpr_depth;
    }
    uint32_t constexpr_steps() const
    {
        return tokens.files.behavior.constexpr_steps;
    }
    /* what the edition of -std= has (language-features.h) */
    bool has(LanguageFeature feature) const
    {
        return tokens.files.behavior.has(feature);
    }
    /* [impl.clang]: -fms-compatibility */
    bool microsoft_compatible() const
    {
        return tokens.files.behavior.microsoft_compatibility;
    }
    /* [ext:clang_matrix_type]: -fenable-matrix */
    bool matrix_enabled() const
    {
        return tokens.files.behavior.enable_matrix;
    }
    /* [expr.new]/14, since C++17; [impl.clang]: or as -faligned-new says */
    bool aligned_new() const
    {
        return tokens.files.behavior.aligned_new.value_or(
            has(LanguageFeature::AlignedAllocation));
    }
    /* [expr.delete]/10, since C++14; [impl.clang]: or as
       -fsized-deallocation says */
    bool sized_deallocation() const
    {
        return tokens.files.behavior.sized_deallocation.value_or(
            has(LanguageFeature::SizedDeallocation));
    }
    frontend::VectorConversions vector_conversions() const
    {
        return tokens.files.behavior.vector_conversions;
    }
    void severities_from(DiagnosticConsumer &consumer)
    {
        severities = consumer;
    }
    Location location(SyntaxElement written) const;
    Location location(SyntaxRef written) const;
    /* the last token of `written` */
    Location last_token(SyntaxElement written) const;
    /* [cpp.pragma]: those `written` begins under */
    LayoutPragmas layout_pragmas(SyntaxElement written) const;
    LayoutPragmas layout_pragmas(Location at) const;
    /* a literal at `at` with a base prefix: 0xff, 0377 or 0b1 */
    bool writes_bits(Location at) const;
    /* [ext:clang_pragma_attribute]: the target("...") features of the
       #pragma clang attribute regions `written` begins in, then `own`, the
       function's own attribute's */
    Optional<Name> target_features(SyntaxRef written, Optional<Name> own);
    /* (a place already found: an instantiation's, from its pattern) */
    static Location location(Location at)
    {
        return at;
    }
    /* whether the name at `at` begins a statement `name = ...` after another
       statement or the block's { */
    bool assigned_by_statement(Location at) const;
    /* whether a ( is after the token at `at` */
    bool is_before_parenthesis(Location at) const;
    /* ... how many arguments are between it and its ')', by the commas (one in
       a template-argument-list counts too: for an error's hint) */
    uint32_t written_argument_count(Location at) const;
    /* whether a ; is between the two places */
    bool ends_statement(Location from, Location to) const;
    /* the token after that at `at`, in the same file: where its name ends, as
       declarators are written */
    static Location following(Location at)
    {
        return Location(at.token + 1);
    }
    /* the token after a node: where an omitted part after it would be */
    Location location_after(SyntaxRef written) const;
    /* a node's last token (a call's closing parenthesis) */
    Location last_location(SyntaxRef written) const;
    /* the '}' that closes the brace at `open` (`open` itself when it is no
       brace) */
    Location closing_brace(Location open) const;
    /* a place's number in the order of the translation unit's tokens: a
       key for what is kept by its place */
    static uint32_t number(Location at)
    {
        return at.token.index();
    }
    /* `a` is written before `b` in the translation unit */
    static bool precedes(Location a, Location b)
    {
        return a.token < b.token;
    }
    /* the file, line and column of a place */
    SourcePosition position(Location at) const;
    SourcePosition position(SourceLocation at) const;
    /* ... whose file's name the program has (__builtin_FILE()) */
    SourcePosition named_position(Location at) const;
    SourcePosition named_position(SourceLocation at) const;
    /* where the #include of the place's file is (0: it was not included) */
    SourceLocation source_location(Location at) const;
    /* ... in the diagnostic engine's own terms (0: nowhere in its files) */
    SourceLocation engine_location(Location at) const;
    /* [basic.pre]/4: the name an identifier is a use of */
    Name name(SyntaxElement identifier);
    /* [expr.sizeof]/5: T, of the sizeof...(T) at `at` */
    Name counted_pack_name(Location at)
    {
        return name(SyntaxElement::from_token(at.token + 3));
    }
    /* [ext:clang_pack_indexing]: T, of the T...[N] whose N is at `index` */
    Name indexed_pack_name(Location index);
    /* ... the name spelled `spelled`: a declaration the compiler makes */
    Name name_of(const char *spelled);
    /* [over.literal]/1: the name of the literal operators of `suffix` */
    Name literal_operator_name(std::string_view suffix);
    /* [lex.ext]/1: where a user-defined-literal's ud-suffix begins in its
       spelling */
    size_t literal_suffix_offset(SyntaxElement literal) const;
    /* [lex.ext]/8: the ud-suffix of a user-defined-string-literal, of any of
       the string-literals concatenated into it, into `out` */
    void string_literal_suffix(SyntaxElement literal,
                               common::Buffer *out) const;
    /* [lex.fcon]: the long double of a floating-point-literal spelled
       `digits`, without separators or suffix */
    ConstantValue long_double_of(std::string_view digits) const;
    /* the name's identifier as written, NUL terminated, and its length */
    const char *spelling(Name name, size_t *length) const;
    /* a token as written, into `out`; its length */
    size_t spelling(SyntaxElement token, common::Buffer *out) const;
    /* ... of all of a node's tokens, nothing between them */
    void tokens_spelled(SyntaxRef written, common::Buffer *out) const;
    /* [dcl.attr.grammar]/4: an attribute-token: its identifier (a
       keyword is one there) without the __ around it that implementations
       allow, and
       its attribute-namespace: none, gnu (also GNU's __attribute__),
       clang (also _Clang), or another */
    enum class AttributeNamespace : uint8_t {
        None,
        Gnu,
        Clang,
        Gsl,
        Msvc,
        Other
    };
    struct AttributeToken {
        std::array<char, 64> identifier{};
        size_t length = 0;
        AttributeNamespace scope = AttributeNamespace::None;
        /* gives it the name `text`; its length */
        size_t identifier_set(std::string_view text)
        {
            memcpy(identifier.data(), text.data(), text.size());
            return text.size();
        }
        bool names(std::string_view text) const
        {
            return text.size() == length &&
                   !memcmp(identifier.data(), text.data(), length);
        }
    };
    AttributeToken attribute_token(const syntax::SyntaxAttribute &a);
    /* the attribute annotate, whose name is the token `name`, as clang
       names it: with its attribute-namespace */
    const char *annotation_name(SyntaxElement name);
    /* [impl.clang]: whether a macro of a system header has the token (a left
       parenthesis or `register`) */
    bool in_system_macro(Location at) const;
    /* a macro's expansion made the token: of its replacement list or of an
       invocation's argument */
    bool from_macro(Location at) const;
    /* TokenStream::in_macro_body */
    bool in_macro_body(Location at) const;
    /* [expr.prim.id.qual]: where the qualified-id starts whose last name is
       at `name` (`name`: of an unqualified one) */
    Location qualified_start(Location name) const;
    /* [stmt.ambig]: the qualified name whose last is at `name` starts a
       statement that would declare something of the type it named: N::a(b);
       or N::a *b; */
    bool reads_as_declaration(Location name) const;
    /* the ) or } that ends the list the token at `inside` is in */
    Location list_end(Location inside) const;
    /* TokenStream::invocation_end */
    SourceLocation invocation_end(Location at) const;
    /* [ext:gnu_asm_labels]: whether `name` is a register of the target */
    bool names_register(Name name) const;
    /* ... the number of the one the target calls `name`, if it is a general
       register */
    Optional<uint32_t> general_register(const char *name) const;
    /* [ext:clang_predefined_names]: the names the preferred_name attributes
       of the translation unit give */
    CheckedSpan<const Name> preferred_names();
    /* [impl.clang]: the type of what the declarator-id at `id` declares, as
       written, into `out`; false when a declarator is around it, or no name
       of a type is there (`auto`) */
    bool written_type_before(Location id, DiagnosticText &out);
    /* ... that of the T(...), T{...} or new-expression that starts at
       `first`; `braced`: of a T{...} alone, a T(...) being a call maybe */
    bool written_type_from(Location first, DiagnosticText &out,
                           bool braced = false);
    /* ... the template-argument-list after the template-name at `name` */
    bool written_arguments(Location name, DiagnosticText &out) const;
    /* ... the requirement that starts at `first`: its expression or type,
       and the token after it, or after the } around it */
    Location written_requirement(Location first, DiagnosticText &out) const;
    bool opens_arguments(TokenIndex t) const;
    /* the identifier is spelled `text` */
    bool spells(SyntaxElement identifier, const char *text);
    /* [ext:clang_nullability]: _Nullable between the class-key `written`
       starts with and the class's name `name` (the parser keeps it out of
       the tree) */
    bool nullable_class(SyntaxRef written, SyntaxElement name);
    /* [lex.name]/3: the name is reserved to the implementation: it has a
       double underscore, or begins with an underscore and an uppercase
       letter (what the implementation declares itself, its builtins) */
    bool is_reserved(Name name) const;
    /* [impl.clang]: whether clang has a builtin of this name */
    bool is_builtin_of_clang(Name name) const;
    /* ... whether the translation unit was given functions of some
       (parser/builtin-definitions.cpp), and whether `at` is in one */
    bool has_builtins() const
    {
        return tokens.has_builtins();
    }
    bool of_builtins(Location at) const
    {
        return tokens.of_builtins(TokenIndex(number(at)));
    }
    /* [lex.literal.kinds]: the literal token's kind, and of an integer
       literal its type ([lex.icon]/3) and value, as the lexer found them */
    LiteralKind literal_kind(SyntaxElement literal);
    /* Token::is_embedded */
    bool is_embedded(SyntaxElement clause) const;
    Type integer_literal_type(SyntaxElement literal);
    bool integer_literal_known(SyntaxElement literal);
    uint64_t integer_literal_value(SyntaxElement literal);
    /* ... of any size, from its digits */
    common::BigInteger integer_literal_number(SyntaxElement literal) const;
    /* [lex.string]: a string-literal's character type (none when the
       lexer refused it) and its code units, its pieces concatenated; the
       i-th of those units */
    FundamentalType string_literal_type(SyntaxElement literal) const;
    StringUnits string_literal_units(SyntaxElement literal) const;
    /* the code units of characters the implementation makes, kept with the
       literals' */
    StringUnits synthesized_units(const char *text, size_t length);
    /* the characters of an ordinary string-literal, escape sequences
       decoded, appended to `out` */
    void characters(StringUnits units, common::Buffer *out) const;
    uint32_t code_unit(StringUnits units, uint32_t i) const;
    /* [lex.string]: the first `count` code units, each of `size` bytes,
       little-endian as the targets are */
    void write_units(StringUnits units, uint32_t count, uint32_t size,
                     uint8_t *bytes) const;
    /* the payload the string of `argument`, __builtin_nan's, gives, an
       integer as strtoull reads it; none: another string, the C library's
       to read, or no string-literal */
    Optional<uint64_t> nan_payload(Expression argument) const;
    /* the items of an os_log() format, a string literal of char, for so many
       arguments after it; none: it is not one */
    Optional<cc::OsLogLayout> os_log_layout(Expression format,
                                            uint32_t arguments) const;
    /* an ordinary string-literal's characters as a name (an asm label's,
       a section's); none for another literal, or one with a null
       character or longer than a symbol may be here */
    Optional<Name> string_name(SyntaxElement literal);
    /* [lex.fcon]/1: a float, double, long double or __float128 literal's
       value (model/constant-value.h); none for one of another type or one
       the lexer could not evaluate */
    Optional<ConstantValue> floating_literal_value(SyntaxElement literal);
    /* [conv.prom], [conv.integral], [conv.bool], [conv.fpprom],
       [conv.double], [conv.fpint]: the value of the arithmetic type `to`
       of `value`, one of `from` (model/constant-value.h); a value the
       destination cannot represent is OutOfRange */
    OperationValue converted_value(ConstantValue value, FundamentalType from,
                                   FundamentalType to) const;
    /* [basic.fundamental]/12: the format of a floating-point type on the
       target */
    common::FloatFormat float_format(FundamentalType type) const;
    /* the binary128 bits of a floating-point type's value, and the value
       of that type the bits, rounded to its format, are */
    common::UInt128 binary128_of(ConstantValue value,
                                 FundamentalType type) const;
    ConstantValue floating_value(common::UInt128 bits,
                                 FundamentalType type) const;
    /* the bytes of a long double or __float128 object holding `value`
       (x87's ten and zeros of its sixteen), and the value bytes hold */
    /* [ext:clang_float16] the two bytes of a _Float16 or __bf16 value
       (kept as a double's bits), a NaN's payload with it, and the kept
       value of those bytes */
    uint16_t half_storage(uint64_t kept, FundamentalType type) const;
    uint64_t half_kept(uint16_t bits, FundamentalType type) const;
    void write_floating(ConstantValue value, FundamentalType type,
                        uint8_t *bytes) const;
    ConstantValue read_floating(const uint8_t *bytes,
                                FundamentalType type) const;
    /* whether `a` of the integral type `from` and `b` of `to` are the same
       number */
    bool same_number(ConstantValue a, FundamentalType from, ConstantValue b,
                     FundamentalType to) const;
    /* an integral or enumeration type's value as the number it is, or
       (is_big_integer) the nearest one 128 bits hold */
    common::Int128 integer_of(ConstantValue value, FundamentalType type) const;
    /* ... whatever its size, and the value of `type` congruent to one */
    common::BigInteger big_integer_of(ConstantValue value,
                                      FundamentalType type) const;
    ConstantValue kept_big_integer(const common::BigInteger &number,
                                   FundamentalType type) const;
    /* an Overflow of `exact`, which is kept as `value` */
    OperationValue overflowed(ConstantValue value,
                              const common::BigInteger &exact) const;
    /* [basic.fundamental]/1-/3: the target's width in bits of an integral
       type, and whether it is signed ([impl.defined]: char's signedness,
       wchar_t's and long's widths) */
    unsigned width(FundamentalType type) const;
    bool is_signed(FundamentalType type) const;
    /* [dcl.init.list]/7: `to`, an integer type, "can represent all the
       values" of `from`, one of `from_width` bits (a bit-field's) */
    bool represents_all(FundamentalType to, FundamentalType from,
                        unsigned from_width) const;
    /* [support.types.layout]/3: "The type size_t is an
       implementation-defined unsigned integer type": unsigned long, or
       unsigned long long where long is narrower than 64 bits (Windows) */
    FundamentalType size_type() const;
    /* [support.types.layout]/2: "The type ptrdiff_t is an
       implementation-defined signed integer type": long, or long long
       where long is narrower than 64 bits (Windows) */
    FundamentalType difference_type() const;
    /* [cstdint.syn]: the target's uint64_t */
    FundamentalType uint64_type() const;
    /* [basic.fundamental], [impl.defined]: a fundamental type's size and
       alignment on the target (each the size, as the LP64 and LLP64
       targets have them); none for void, _BitInt and the va_list types */
    Optional<ObjectLayout> fundamental_layout(FundamentalType type) const;
    /* [impl.clang]: what the target's __builtin_va_list is */
    VaListForm va_list_form() const;
    /* [abi:class-types]: the classes are laid out as Microsoft's compiler
       does */
    bool microsoft_layout() const;
    /* [ext:microsoft_calling_convention]: __ptr32 makes a pointer of 4
       bytes */
    bool has_narrow_pointers() const;
    /* ImplementationDefinedBehavior::apple_layout */
    bool apple_layout() const;
    bool microsoft_bit_fields() const;
    /* -fstrict-flex-arrays=N */
    uint8_t strict_flexible_arrays() const;
    /* [ext:microsoft_declspec]: -fms-extensions */
    bool microsoft_extensions() const;
    /* [impl.clang]: AAPCS64's unnamed and zero-width bit-fields align the
       class as their types do */
    bool unnamed_bit_fields_align() const;
    bool is_x86_64() const;
    bool is_wasm() const;
    /* [ext:clang_musttail]: the target can jump to a function */
    bool has_tail_calls() const;
    bool is_arm64() const;
    /* [ext:clang_bit_int]: the target's widest _BitInt */
    uint32_t bit_int_maximum() const;
    bool is_windows() const;
    frontend::FormatTarget format_target() const;
    /* [ext:microsoft_declspec]: `declared` dllimport: it is another DLL's, an
       inline one too, and its address known when that is loaded */
    bool is_imported(Declaration declared) const;
    /* [basic.fundamental]/12: the fraction bits of long double on the
       target (52, 63 or 112) */
    unsigned long_double_fraction_bits() const;
    /* [ext:gnu_float128]: the target's __float128 (x86-64's) */
    bool has_float128() const;
    /* [ext:gnu_vector_size]: a vector larger than 16 bytes is aligned to
       its size (not on AArch64) */
    bool vector_alignment_uncapped() const;
    /* -fexceptions: a handler runs */
    bool exceptions() const;
    /* -frtti */
    bool rtti() const;
    /* [ext:gnu_library_builtins]: memcpy by its plain name is the builtin */
    bool builtin_memcpy() const;
    bool builtin_alloca() const;
    /* [basic.compound]: a pointer's */
    ObjectLayout pointer_layout() const;
    /* [conv.integral]/3: "Otherwise, the result is the unique value of the
       destination type that is congruent to the source integer modulo 2^N,
       where N is the width of the destination type"; [conv.bool]/1: zero
       is false, any other value true.  A value of the model is kept in 64
       bits, sign-extended for a signed type */
    uint64_t integral_value(uint64_t value, FundamentalType to) const;
    /* [expr.mul] to [expr.or]: `left` op `right`, values of
       the operands' types (the common type, [expr.arith.conv]; a shift's
       right operand has its own); a comparison's is 0 or 1.  Where the
       result is not "mathematically defined or not in the range of
       representable values for its type" ([expr.pre]/4) the fault says
       why, and `value` holds the wrapped result */
    OperationValue binary_value(BinaryOperator op, ConstantValue left,
                                FundamentalType left_type, ConstantValue right,
                                FundamentalType right_type) const;
    /* [expr.unary.op]/7-/10: op `operand`, a value of the promoted type
       `type` (bool for !) */
    OperationValue unary_value(UnaryOperator op, ConstantValue operand,
                               FundamentalType type) const;

    /* [ext:gnu_pragmas]: the visibility #pragma GCC visibility gives what
       is declared at `at` */
    SymbolVisibility pragma_visibility(Location at);
    /* `written` is a namespace-definition with a visibility attribute */
    void attributed_namespace(SyntaxRef written);
    /* [ext:gnu_pragmas] #pragma weak and redefine_extname, in order: how
       many there are, those that ran before `written`, the i-th, and one
       reported (its name the message's last argument) */
    size_t symbol_pragma_count() const;
    size_t symbol_pragmas_before(SyntaxRef written);
    SymbolPragma symbol_pragma(size_t i) const;
    void report(const SymbolPragma &pragma, DiagnosticId id);
    void report_not_applied(const SymbolPragma &pragma, bool variable);

  private:
    TokenStream &tokens;
    OwnedArray<Name> preferred;
    bool preferred_found = false;
    Optional<DiagnosticConsumer &> severities;
    /* (what the values asked for are is not changed by keeping them) */
    mutable BigIntegers big_integers;
    OperationValue big_binary(BinaryOperator op, ConstantValue left,
                              FundamentalType left_type, ConstantValue right,
                              FundamentalType right_type) const;
    OperationValue big_truncated(common::UInt128 value,
                                 FundamentalType to) const;
};

} // namespace cplusplus::sema
