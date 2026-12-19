/*
 * allocation-functions.cpp: [basic.stc.dynamic] Dynamic storage duration: the
 * allocation and deallocation functions, their declarations' rules and the
 * global ones every translation unit has.
 *
 * [basic.stc.dynamic]/1: "A C++ implementation provides access to, and
 * management of, dynamic storage via the global allocation functions
 * operator new and operator new[] and the global deallocation functions
 * operator delete and operator delete[]."
 */
#include <array>
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"

namespace cplusplus
{

/*
 * [basic.stc.dynamic]/2: "The following allocation and deallocation
 * functions ([support.dynamic]) are implicitly declared in global scope in
 * each translation unit of a program.
 *
 *     [[nodiscard]] void* operator new(std::size_t);
 *     void operator delete(void*) noexcept;
 *     void operator delete(void*, std::size_t) noexcept;
 *     ..."
 *
 * The forms with std::align_val_t are not declared: no type has
 * new-extended alignment here (new-expression.cpp refuses one).  The sized
 * operator delete is C++14's (N3778).  "These implicit declarations
 * introduce only the function names operator new, operator new[], operator
 * delete, and operator delete[]."
 */
void SemanticAnalysis::implicit_allocation_functions()
{
    if (allocation_functions_declared)
        return;
    allocation_functions_declared = true;
    QualifiedType size = QualifiedType::make(
        type_table.fundamental(size_fundamental_type()), cv_none);
    QualifiedType v = QualifiedType::make(
        type_table.fundamental(FundamentalType::Void), cv_none);
    QualifiedType pointer =
        QualifiedType::make(type_table.pointer_to(v), cv_none);
    bool sized = tokens.files.behavior.has(LanguageFeature::SizedDeallocation);
    struct Form {
        AllocationFunction kind;
        bool sized;
    };
    const auto forms = std::to_array<const Form>({
        {.kind = AllocationFunction::New, .sized = false},
        {.kind = AllocationFunction::NewArray, .sized = false},
        {.kind = AllocationFunction::Delete, .sized = false},
        {.kind = AllocationFunction::Delete, .sized = true},
        {.kind = AllocationFunction::DeleteArray, .sized = false},
        {.kind = AllocationFunction::DeleteArray, .sized = true},
    });
    for (const Form &f : forms) {
        if (f.sized && !sized)
            continue;
        bool allocation = f.kind == AllocationFunction::New ||
                          f.kind == AllocationFunction::NewArray;
        std::array<QualifiedType, 2> parameters = {pointer, size};
        QualifiedType result = v;
        uint32_t count = 1;
        if (allocation) {
            parameters[0] = size;
            result = pointer;
        } else if (f.sized) {
            count = 2;
        }
        declare_implicit_allocation_function(f.kind, result, parameters.data(),
                                             count);
    }
}

/*
 * Walks the chain from FIRST (a held name or a mixed chain: the links stay
 * raw): true when a link other than E has E's type, else false with LAST the
 * chain's final link.
 */
static bool find_declared_overload(const SemanticAnalysis &analysis,
                                   EntityIndex first, EntityIndex e,
                                   EntityIndex &last)
{
    const QualifiedType type = analysis.declared_of(e).type();
    for (sema::Declared overload : analysis.overloads_of(first)) {
        last = overload;
        if (overload != e && analysis.declared_of(overload).type() == type)
            return true;
    }
    return false;
}

/* one implicit declaration, appended to the global overloads of its name */
void SemanticAnalysis::declare_implicit_allocation_function(
    AllocationFunction kind, QualifiedType result,
    const QualifiedType *parameters, uint32_t count)
{
    bool allocation =
        kind == AllocationFunction::New || kind == AllocationFunction::NewArray;
    uint32_t name = allocation_function_name(kind);
    const sema::FunctionDeclaration e = new_function(name, global_scope());
    /* [basic.stc.dynamic]/2: the deallocation functions are declared
       noexcept, part of their type since C++17 */
    bool non_throwing =
        !allocation && tokens.files.behavior.has(
                           LanguageFeature::ExceptionSpecificationInType);
    e.declare_type(QualifiedType::make(
        type_table.function(result, {parameters, count}, false, non_throwing),
        cv_none));
    e.declare_linkage(Entity::Linkage::External);
    e.declare_operator();
    e.declare_allocation(kind);
    e.declare_implicit();
    /* [except.spec]/12: a deallocation function with no explicit
       noexcept-specifier has a non-throwing exception specification; an
       allocation function's (C++03's throw(std::bad_alloc)) is left
       unrecorded */
    if (!allocation)
        e.declare_nothrow();
    EntityIndex first = index_of(global_scope().bound(name));
    if (!first) {
        e.bind_in(global_scope());
        return;
    }
    EntityIndex last = first;
    if (find_declared_overload(*this, first, e, last))
        /* the program declared it already: the same function */
        return;
    e.follow(function_of(last));
}

/*
 * The forms with std::align_val_t ([new.delete.single]/1, the declarations
 * of <new>), which clang also declares implicitly for its __builtin_operator_new
 * and __builtin_operator_delete when aligned allocation is on, before <new>
 * is included: declared when std::align_val_t has been, once.  The sized
 * form follows the other deallocation functions.
 */
void SemanticAnalysis::implicit_aligned_allocation_functions()
{
    if (aligned_allocation_declared ||
        !tokens.files.behavior.has(LanguageFeature::AlignedAllocation))
        return;
    const Optional<sema::Scope> std_ = std_scope();
    if (!std_)
        return;
    LookupResult found = lookup_in_namespace(
        std_.value(), tokens.files.identifiers.intern("align_val_t", 11) + 1,
        LookupFilter::Any);
    if (found.ambiguous || !found.entity ||
        found.entity->entity().kind != Entity::Kind::Enumeration)
        return;
    aligned_allocation_declared = true;
    QualifiedType align =
        QualifiedType::make(found.entity->type().unqualified(), cv_none);
    QualifiedType size = QualifiedType::make(
        type_table.fundamental(size_fundamental_type()), cv_none);
    QualifiedType v = QualifiedType::make(
        type_table.fundamental(FundamentalType::Void), cv_none);
    QualifiedType pointer =
        QualifiedType::make(type_table.pointer_to(v), cv_none);
    std::array<QualifiedType, 2> new_parameters = {size, align};
    for (AllocationFunction kind :
         {AllocationFunction::New, AllocationFunction::NewArray})
        declare_implicit_allocation_function(kind, pointer,
                                             new_parameters.data(), 2);
    for (AllocationFunction kind :
         {AllocationFunction::Delete, AllocationFunction::DeleteArray}) {
        std::array<QualifiedType, 3> delete_parameters = {pointer, align,
                                                          align};
        declare_implicit_allocation_function(kind, v, delete_parameters.data(),
                                             2);
        if (tokens.files.behavior.has(LanguageFeature::SizedDeallocation)) {
            delete_parameters[1] = size;
            delete_parameters[2] = align;
            declare_implicit_allocation_function(kind, v,
                                                 delete_parameters.data(), 3);
        }
    }
}

/* std::align_val_t, when <new> declared it (and the aligned forms with it) */
bool SemanticAnalysis::align_val_type(QualifiedType &type)
{
    implicit_aligned_allocation_functions();
    if (!aligned_allocation_declared)
        return false;
    const Optional<sema::Scope> std_ = std_scope();
    LookupResult found = lookup_in_namespace(
        std_.value(), tokens.files.identifiers.intern("align_val_t", 11) + 1,
        LookupFilter::Any);
    type = QualifiedType::make(found.entity->type().unqualified(), cv_none);
    return true;
}

/*
 * [ext:gnu_library_builtins] clang's __builtin_operator_new and
 * __builtin_operator_delete (libc++'s <__new/allocate.h>): a call of the
 * replaceable global allocation or deallocation function, found as
 * ::operator new or ::operator delete is ([basic.stc.dynamic]/1, [expr.new]/9
 * for the forms the program declares, such as std::align_val_t's); a class's
 * own operator is not considered.  The name of any other spelling is 0.
 */
Optional<sema::Declared> SemanticAnalysis::allocation_builtin(uint32_t name)
{
    if (!tokens.files.behavior.has(Extension::GnuLibraryBuiltins))
        return {};
    size_t length = 0;
    const char *spelling = tokens.files.identifiers.spelling(name - 1, &length);
    AllocationFunction kind{};
    if (length == 22 && !memcmp(spelling, "__builtin_operator_new", 22))
        kind = AllocationFunction::New;
    else if (length == 25 && !memcmp(spelling, "__builtin_operator_delete", 25))
        kind = AllocationFunction::Delete;
    else
        return {};
    implicit_allocation_functions();
    implicit_aligned_allocation_functions();
    EntityIndex found =
        index_of(global_scope().bound(allocation_function_name(kind)));
    /* a name a global allocation function template holds (LLVM's
       operator new(size_t, BumpPtrAllocatorImpl<...> &)): its functions,
       the replaceable ones among them, are template_name_functions' */
    if (found && declared_of(found).entity().kind == Entity::Kind::None &&
        declared_of(found).entity().held_by_template) {
        OwnedArray<sema::Function> functions;
        inline_set_functions(declared_of(found), functions);
        if (functions.empty())
            return {};
        return functions[0];
    }
    return declared_or_none(found);
}

/* whether the type t is the class or enumeration of that kind and NAME in
   namespace std */
bool SemanticAnalysis::named_in_std(TypeIndex t, Entity::Kind kind,
                                    const char *name) const
{
    const struct Type &k = type_table[t];
    if (!k.entity || declared_of(k.entity).entity().kind != kind)
        return false;
    uint32_t wanted = tokens.files.identifiers.intern(
                          name, static_cast<uint32_t>(strlen(name))) +
                      1;
    return declared_of(k.entity).name() == wanted &&
           declaring_scope(k.entity).std_namespace();
}

/* [ext:gnu_library_builtins] the function a __builtin_operator_new or
   __builtin_operator_delete call chose is a usual one, as clang has it
   (its "selects non-usual allocation function"): std::size_t (void * for
   deallocation), then std::size_t when sized deallocation is on
   (deallocation only), std::align_val_t when aligned allocation is, and
   const std::nothrow_t &, each optional, in that order */
bool SemanticAnalysis::usual_global_allocation(sema::Function f,
                                               bool deallocation)
{
    const Entity &x = f.entity();
    if (!x.enclosing.is_global() || x.kind != Entity::Kind::Function ||
        type_table[x.type.unqualified()].variadic)
        return false;
    CheckedSpan<const QualifiedType> parameters =
        type_table.parameters(x.type.unqualified());
    TypeIndex size = type_table.fundamental(size_fundamental_type());
    TypeIndex pointer = type_table.pointer_to(QualifiedType::make(
        type_table.fundamental(FundamentalType::Void), cv_none));
    TypeIndex first = size;
    if (deallocation)
        first = pointer;
    if (parameters.empty() || parameters[0].cv() ||
        parameters[0].unqualified() != first)
        return false;
    size_t i = 1;
    if (deallocation && i < parameters.size() &&
        parameters[i].unqualified() == size && !parameters[i].cv() &&
        tokens.files.behavior.has(LanguageFeature::SizedDeallocation))
        i++;
    if (i < parameters.size() && !parameters[i].cv() &&
        named_in_std(parameters[i].unqualified(), Entity::Kind::Enumeration,
                     "align_val_t") &&
        tokens.files.behavior.has(LanguageFeature::AlignedAllocation))
        i++;
    if (i < parameters.size()) {
        const struct Type &r = type_table[parameters[i].unqualified()];
        if (r.kind == Type::Kind::LvalueReference &&
            r.operand.cv() == cv_const &&
            named_in_std(r.operand.unqualified(), Entity::Kind::ClassType,
                         "nothrow_t"))
            i++;
    }
    return i == parameters.size();
}

/* the operator new and operator delete tokens of the translation unit:
   each a declaration's name (or a call's, counted too: a smaller count
   would conclude more) */
uint32_t SemanticAnalysis::allocation_names_spelled(TokenIndex before)
{
    uint32_t count = 0;
    size_t end = tokens.made();
    if (before && before.index() < end)
        end = before.index();
    for (size_t i = 0; i + 1 < end; i++) {
        const Token &t = tokens[TokenIndex{static_cast<uint32_t>(i)}];
        if (t.kind != TokenKind::Keyword ||
            syntax_parser.keyword_of(t) != StandardKeyword::Operator)
            continue;
        const Token &next = tokens[TokenIndex{static_cast<uint32_t>(i + 1)}];
        if (next.kind == TokenKind::Keyword &&
            (syntax_parser.keyword_of(next) == StandardKeyword::New ||
             syntax_parser.keyword_of(next) == StandardKeyword::Delete))
            count++;
    }
    if (!before)
        allocation_names_answered = count;
    return count;
}

/* an error in an allocation function's declaration: clang recovers, the
   function declared and invalid (invalid_allocation) */
AnalysisResult SemanticAnalysis::invalid_allocation_function(
    sema::Function f, SyntaxRef n, const char *rule, const char *subclause)
{
    declaration_of(f).declare_invalid_allocation();
    return recovered_error_at(n.first_token(), rule, subclause);
}

/*
 * [basic.stc.dynamic.allocation]/1: "An allocation function shall be a
 * class member function or a global function; a program is ill-formed if an
 * allocation function is declared in a namespace scope other than global
 * scope or declared static in global scope.  The return type shall be
 * void*.  The first parameter shall have type std::size_t
 * ([support.types]).  The first parameter shall not have an associated
 * default argument ([dcl.fct.default])."
 *
 * [basic.stc.dynamic.deallocation]/1: "Deallocation functions shall be class
 * member functions or global functions; a program is ill-formed if
 * deallocation functions are declared in a namespace scope other than global
 * scope or declared static in global scope."  /3: "Each deallocation
 * function shall return void. ... the type of its first parameter shall be
 * void*."  A destroying operator delete (/2) is not analysed.
 *
 * [class.free]/1: "Any allocation function for a class T is a static member
 * (even if not explicitly declared static)", and /3 the same of a
 * deallocation function.
 *
 * [impl.clang] a violation is an error clang recovers from: the function is
 * declared and its class stays usable (invalid_allocation_function).
 */
AnalysisResult
SemanticAnalysis::allocation_function_declaration(SyntaxRef n, sema::Function f)
{
    const Entity &x = f.entity();
    bool allocation = x.details().allocation == AllocationFunction::New ||
                      x.details().allocation == AllocationFunction::NewArray;
    const char *subclause = "basic.stc.dynamic.deallocation";
    if (allocation)
        subclause = "basic.stc.dynamic.allocation";
    bool member = f.member();
    if (member) {
        declaration_of(f).declare_static_member();
    } else if (!x.enclosing.is_global()) {
        return invalid_allocation_function(
            function_of(f), n,
            "an allocation or deallocation function shall be a "
            "class member function or a global function",
            subclause);
    } else if (x.linkage_of_name == Entity::Linkage::Internal &&
               !x.unnamed_type_linkage) {
        /* (internal linkage by the static specifier: one by a parameter
           of a type of an unnamed namespace is [impl.clang]'s, no
           declaration static) */
        return invalid_allocation_function(
            function_of(f), n,
            "an allocation or deallocation function shall not "
            "be declared static in global scope",
            subclause);
    }
    /* (interned before the references into type_table below are taken) */
    QualifiedType size = QualifiedType::make(
        type_table.fundamental(size_fundamental_type()), cv_none);
    /* (a member of a class template whose first parameter is a dependent
       type was reported where the template was defined) */
    if (instantiation_depth)
        for (TokenIndex t : dependent_allocation_errors)
            if (t >= n.first_token() && t < n.end_token()) {
                declaration_of(f).declare_invalid_allocation();
                return AnalysisResult::WellFormed;
            }
    const struct Type &function = type_table[x.type.unqualified()];
    CheckedSpan<const QualifiedType> parameters =
        type_table.parameters(x.type.unqualified());
    const struct Type &result = type_table[function.operand.unqualified()];
    if (allocation) {
        bool returns_pointer =
            result.kind == Type::Kind::Pointer && !function.operand.cv() &&
            fundamental_of(result.operand) == FundamentalType::Void &&
            !result.operand.cv();
        if (!returns_pointer)
            return invalid_allocation_function(
                function_of(f), n,
                "the return type of an allocation function "
                "shall be void*",
                subclause);
        /* a first parameter of class type: C++26's type-aware allocation
           functions (std::type_identity<T>, P2719), which C++20 has no
           rules for */
        /* [impl.clang] a dependent first parameter type is the template's
           error ("cannot take a dependent type as its 1st parameter") */
        if (function.parameter_count &&
            type_table[parameters[0].unqualified()].kind ==
                Type::Kind::Dependent)
            return invalid_allocation_function(
                function_of(f), n,
                "the first parameter of an allocation function "
                "shall have type std::size_t, not a dependent type",
                subclause);
        if (function.parameter_count &&
            type_table[parameters[0].unqualified()].kind ==
                Type::Kind::ClassType)
            return not_supported_because(n, subclause,
                                         "an allocation function whose first "
                                         "parameter is class or dependent");
        if (!function.parameter_count || !(parameters[0] == size))
            return invalid_allocation_function(
                function_of(f), n,
                "the first parameter of an allocation function "
                "shall have type std::size_t",
                subclause);
        /* /1: "The first parameter shall not have an associated default
           argument"; a later one may (LLVM's operator new(size_t,
           MCContext &, size_t Alignment = 8)); default_arguments counts the
           last parameters that have one */
        if (x.unknown_defaults)
            return not_supported_because(
                n, subclause, "an allocation function with default arguments");
        if (x.details().default_arguments >= function.parameter_count &&
            x.details().default_arguments)
            return invalid_allocation_function(
                function_of(f), n,
                "the first parameter of an allocation function "
                "shall not have a default argument",
                subclause);
        allocation_declarations_analysed++;
        return AnalysisResult::WellFormed;
    }
    if (result.kind != Type::Kind::Fundamental ||
        result.fundamental != FundamentalType::Void || function.operand.cv())
        return invalid_allocation_function(
            function_of(f), n, "each deallocation function shall return void",
            subclause);
    bool void_pointer = false;
    if (function.parameter_count) {
        const struct Type &first = type_table[parameters[0].unqualified()];
        void_pointer = first.kind == Type::Kind::Pointer &&
                       !parameters[0].cv() &&
                       fundamental_of(first.operand) == FundamentalType::Void &&
                       !first.operand.cv();
    }
    /* (clang: one that is no member is "just a placement delete") */
    if (member && function.parameter_count >= 2 &&
        destroying_delete_tag(parameters[1])) {
        /* [basic.stc.dynamic.deallocation]/2: "A destroying operator
           delete shall be a class member function named operator
           delete."; /3: "If the function is a destroying operator delete
           declared in class type C, the type of its first parameter shall
           be C*" */
        const struct Type &first = type_table[parameters[0].unqualified()];
        if (first.kind != Type::Kind::Pointer || parameters[0].cv() ||
            first.operand.cv() ||
            type_table[first.operand.unqualified()].kind !=
                Type::Kind::ClassType ||
            type_table[first.operand.unqualified()].entity != x.enclosing)
            return invalid_allocation_function(
                function_of(f), n,
                "the first parameter of a destroying "
                "operator delete shall be C*",
                subclause);
        /* /5: a usual one may take std::size_t, then
           std::align_val_t, after the tag */
        bool usual = function.parameter_count <= 4;
        uint32_t next = 2;
        if (usual && next < function.parameter_count &&
            parameters[next].unqualified() ==
                type_table.fundamental(size_fundamental_type()))
            next++;
        QualifiedType alignment = parameters[0];
        if (usual && next < function.parameter_count &&
            align_val_type(alignment) &&
            parameters[next].unqualified() == alignment.unqualified())
            next++;
        if (next != function.parameter_count || x.details().default_arguments ||
            x.unknown_defaults || function.variadic)
            return not_supported_because(n, subclause,
                                         "a destroying operator delete with "
                                         "extra parameters or defaults");
        allocation_declarations_analysed++;
        return AnalysisResult::WellFormed;
    }
    /* [basic.stc.dynamic.deallocation]/2: "The first parameter shall be of
       type void*" (a destroying one's, above, aside); the ill-formed
       declaration is no candidate (from C++26 a type-aware one,
       P2719, takes std::type_identity<T> first: not judged) */
    if (!void_pointer &&
        tokens.files.behavior.edition < StandardEdition::Cplusplus26) {
        allocation_declarations_analysed++;
        return invalid_allocation_function(
            function_of(f), n,
            "the first parameter of a deallocation function "
            "shall be of type void*",
            subclause);
    }
    if (!void_pointer)
        return not_supported_because(
            n, subclause,
            "a deallocation function whose first parameter is not void*");
    if (x.details().default_arguments || x.unknown_defaults)
        return not_supported_because(
            n, subclause, "a deallocation function with default arguments");
    allocation_declarations_analysed++;
    return AnalysisResult::WellFormed;
}

/* whether t is std::destroying_delete_t ([support.types.byteops] <new>) */
bool SemanticAnalysis::destroying_delete_tag(QualifiedType t) const
{
    const struct Type &c = type_table[t.unqualified()];
    if (c.kind != Type::Kind::ClassType)
        return false;
    const Optional<sema::Scope> std_ = std_scope();
    if (!std_)
        return false;
    LookupResult found = lookup_in_namespace(
        std_.value(),
        tokens.files.identifiers.intern("destroying_delete_t", 19) + 1,
        LookupFilter::Any);
    return !found.ambiguous && found.entity &&
           index_of(found.entity) == c.entity;
}

/*
 * [new.delete.placement]/1: whether f is the reserved non-allocating form
 * ::operator new(std::size_t, void *) (or the array form's), declared in
 * the global namespace; clang's isReservedGlobalPlacementOperator.
 */
bool sema::Function::reserved_placement() const
{
    const SemanticAnalysis &analysis = current_analysis();
    const Entity &x = entity();
    if (!x.enclosing.is_global() || x.kind != Entity::Kind::Function)
        return false;
    const struct Type &function = analysis.type_table[x.type.unqualified()];
    if (function.parameter_count != 2)
        return false;
    QualifiedType second =
        analysis.type_table.parameters(x.type.unqualified())[1];
    const struct Type &pointer = analysis.type_table[second.unqualified()];
    return pointer.kind == Type::Kind::Pointer && !second.cv() &&
           analysis.fundamental_of(pointer.operand) == FundamentalType::Void &&
           !pointer.operand.cv();
}

} // namespace cplusplus
