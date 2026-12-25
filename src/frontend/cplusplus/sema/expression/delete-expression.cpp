/*
 * delete-expression.cpp: [expr.delete] Delete.
 *
 *     delete-expression:
 *         ::_opt delete cast-expression
 *         ::_opt delete [ ] cast-expression
 */
#include <algorithm>
#include "common/keep-extremum.h"

#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"

namespace cplusplus
{

/*
 * [expr.delete]/1: "The operand shall be of pointer to object type or of
 * class type. ... The delete-expression's result has type void."  /6: "If
 * the value of the operand of the delete-expression is not a null pointer
 * value ..., the delete-expression will invoke the destructor (if any) for
 * the object or the elements of the array being deleted."  /7: "the
 * delete-expression shall call a deallocation function".
 *
 * A class with a virtual destructor is destroyed and deallocated by its
 * deleting destructor, called through the virtual table.
 *
 * Not analysed: an operand of class type (/2), a pointer to void or to an
 * incomplete class (/5), a destroying operator delete and
 * new-extended alignment (/10).
 */
AnalysisResult SemanticAnalysis::delete_expression(DeleteExpression n,
                                                   ExpressionMeaning &m)
{
    TokenIndex at = n.first_token();
    uint32_t count = n.size();
    uint32_t i = 0;
    bool global = false;
    if (first_element(n.elements()).is_token() &&
        tokens[first_element(n.elements()).token()].kind ==
            TokenKind::OperatorOrPunctuator) {
        global = true;
        i++;
    }
    i++; /* delete */
    if (count < i + 1)
        return not_supported_because(n, "expr.delete",
                                     "a delete-expression with no operand");
    /* delete [ ] cast-expression */
    bool array = count - i == 3;
    ExpressionMeaning operand;
    VTRY(r, expression(first_element(n.elements(count - 1)), operand));
    if (type_table[operand.type.unqualified()].kind == Type::Kind::ClassType) {
        /* /1: "the class type shall have a single non-explicit conversion
           function to a pointer to object type"; /2: "the operand is
           converted to a pointer type by calling the above-mentioned
           conversion function" */
        const sema::Class cls = class_of(operand.type);
        require_complete(cls);
        OwnedArray<sema::Function> functions;
        OwnedArray<sema::Declared> templates;
        QualifiedType to;
        unsigned pointers = 0;
        bool followed = visible_conversion_functions(cls, functions, templates);
        /* (clang skips conversion function templates here) */
        if (followed)
            for (sema::Function f : functions) {
                if (entity_table[f].explicit_)
                    continue;
                QualifiedType result =
                    conversion_function_result(function_of(f)).type;
                if (type_table[result.unqualified()].kind !=
                    Type::Kind::Pointer)
                    continue;
                QualifiedType target =
                    QualifiedType::make(result.unqualified(), cv_none);
                if (!pointers) {
                    to = target;
                    pointers = 1;
                } else if (to != target) {
                    pointers++;
                }
            }
        /* /1: an incomplete class has no conversion function to find */
        if (!cls.defined())
            return ill_formed(n,
                              "the operand of a delete-expression shall not "
                              "be of incomplete class type",
                              "expr.delete");
        /* /1: no conversion function to a pointer to object type, or more
           than one, ambiguous */
        if (followed && pointers == 0)
            return ill_formed(n,
                              "the operand of class type shall have a "
                              "non-explicit conversion function to a pointer "
                              "to object type",
                              "expr.delete");
        if (followed && pointers > 1)
            return ill_formed(n,
                              "the operand of class type shall have a single "
                              "non-explicit conversion function to a pointer "
                              "to object type",
                              "expr.delete");
        bool converted = false;
        if (pointers == 1)
            VTRY_SET(r, conversion_function_call(n, operand, to, false)
                            .into(converted));
        if (!converted)
            return not_supported_because(
                n, "expr.delete",
                "a delete whose operand has class type without one pointer "
                "conversion function that analysis follows");
    }
    VTRY_SET(r, operand_value(n, operand));
    const struct Type &pointer = type_table[operand.type.unqualified()];
    if (pointer.kind != Type::Kind::Pointer)
        return ill_formed(n,
                          "the operand shall be of pointer to object type or "
                          "of class type",
                          "expr.delete");
    QualifiedType object_type = pointer.operand;
    const struct Type &object = type_table[object_type.unqualified()];
    if (object.kind == Type::Kind::Function)
        return ill_formed(n,
                          "the operand shall be of pointer to object type or "
                          "of class type",
                          "expr.delete");
    bool void_object = object.kind == Type::Kind::Fundamental &&
                       object.fundamental == FundamentalType::Void;
    if (void_object && tokens.files.behavior.has(
                           LanguageFeature::DeleteOfIncompleteTypeIllFormed))
        return ill_formed(n,
                          "the operand of delete shall not be a pointer to an "
                          "incomplete type such as void",
                          "expr.delete");
    /* [impl.clang] before C++26 a warning, "cannot delete expression with
       pointer-to-'void' type", the storage freed by operator delete */
    if (void_object)
        VTRY_SET(r, recoverable_extension_used(
                        DiagnosticId::SemaDeleteVoidPointer, n.first_token()));
    Optional<sema::Class> c;
    /* (void is incomplete: the unsized global deallocation function, no
       destructor, as for an incomplete class) */
    bool incomplete = void_object;
    if (object.kind == Type::Kind::ClassType) {
        require_complete(declared_or_none(object.entity));
        if (entity_table[object.entity].kind == Entity::Kind::ClassType)
            c = class_of(object.entity);
        if (!c || !c->complete()) {
            /* /5: "If the object being deleted has incomplete class type at
               the point of deletion and the complete class has a
               non-trivial destructor or a deallocation function, the
               behavior is undefined."  Otherwise it is well-formed: call the
               unsized global deallocation function with no destructor. */
            incomplete = true;
            c = {};
        }
    }
    uint64_t size = 0;
    if (!incomplete) {
        size = size_of_type(object_type);
        if (!size && !no_bytes_type(object_type))
            return not_supported_because(
                n, "expr.delete", "a delete of a type with no known size");
    }
    /* [basic.align]/3: new-extended alignment: the deallocation function
       with std::align_val_t is preferred ([expr.delete]/10) */
    bool over_aligned =
        !incomplete && alignment_of_type(object_type) > 16 &&
        tokens.files.behavior.has(LanguageFeature::AlignedAllocation);
    QualifiedType align_type;
    if (!incomplete && alignment_of_type(object_type) > 16 &&
        (!over_aligned || !align_val_type(align_type) ||
         (c && entity_table[*c].details().destructor &&
          entity_table[entity_table[*c].details().destructor].virtual_)))
        return not_supported_because(n, "expr.delete",
                                     "an over-aligned delete without aligned "
                                     "deallocation or with virtual dtor");
    /* the operand's value, which the destructor and the deallocation
       function are given; /11 (a note): "Any cv-qualifiers in the type of
       the deleted object are ignored when forming this argument." */
    QualifiedType unqualified =
        QualifiedType::make(object_type.unqualified(), cv_none);
    ExpressionMeaning deleted;
    deleted.type =
        QualifiedType::make(type_table.pointer_to(unqualified), cv_none);
    deleted.category = ValueCategory::Prvalue;
    deleted.evaluation = Constness::NotConstant;
    deleted.node = expression_node(SemanticNode::Kind::Allocated, deleted, at);
    SemanticIndex destroyed = {};
    /* [abi:array-cookies]: an array of a class with a non-trivial
       destructor has its count before its elements */
    uint64_t cookie = 0;
    if (array) {
        VTRY_SET(r, array_cookie(n, c, object_type, global, cookie));
    }
    /* [expr.delete]/10: "If any of the deallocation functions is a
       destroying operator delete, all deallocation functions that are not
       destroying operator deletes are eliminated"; /6: it is the function
       that destroys the object, no destructor is invoked */
    Optional<sema::Function> destroying = {};
    bool destroying_virtual = false;
    if (c && !global && !array) {
        OwnedArray<sema::Function> set;
        bool in_class = false;
        VTRY_SET(r, allocation_functions(n, AllocationFunction::Delete, c, set,
                                         in_class));
        /* by a parameter of type std::align_val_t, then by one of type
           std::size_t */
        std::array<std::array<Optional<sema::Function>, 2>, 2> found;
        QualifiedType alignment;
        const bool have_alignment = align_val_type(alignment);
        for (sema::Function f : set) {
            const sema::FunctionType ft = signature(f);
            uint32_t parameters = ft.parameter_count();
            if (!in_class || parameters < 2 ||
                !destroying_delete_tag(ft.parameters()[1]))
                continue;
            const bool with_alignment =
                have_alignment && ft.parameters()[parameters - 1] == alignment;
            if (with_alignment)
                parameters--;
            const bool with_size =
                parameters == 3 &&
                ft.parameters()[2].unqualified() ==
                    type_table.fundamental(size_fundamental_type());
            if (parameters == 2 || with_size)
                found[static_cast<size_t>(with_alignment)]
                     [static_cast<size_t>(with_size)] = f;
        }
        /* /10.3: "If the type has new-extended alignment, a function with a
           parameter of type std::align_val_t is preferred; otherwise a
           function without such a parameter is preferred. ... If no preferred
           function is found, all non-preferred functions are considered."
           /10.4: "If the deallocation functions have class scope, the one
           without a parameter of type std::size_t is selected." */
        for (const bool with_alignment : {over_aligned, !over_aligned})
            for (Optional<sema::Function> f :
                 found[static_cast<size_t>(with_alignment)])
                if (!destroying)
                    destroying = f;
        if (destroying && entity_table[*c].details().destructor &&
            entity_table[entity_table[*c].details().destructor].virtual_)
        /* the deleting destructor calls it (virtual-function.cpp), as the
               virtual destructor's delete does */
        {
            destroying = {};
            destroying_virtual = true;
        }
    }
    if (destroying) {
        VTRY(allowed, member_access_allowed(at, destroying.value(), c));
        ExpressionMeaning tag;
        tag.type = signature(destroying.value()).parameters()[1];
        tag.category = ValueCategory::Prvalue;
        tag.evaluation = Constness::NotConstant;
        tag.node = expression_node(SemanticNode::Kind::Zero, tag, at);
        OwnedArray<ExpressionMeaning> arguments;
        arguments.append(deleted);
        arguments.append(tag);
        /* /11: the size and the alignment of the deleted object are the
           arguments of the others */
        const uint32_t parameter_count =
            signature(destroying.value()).parameter_count();
        for (uint32_t k = 2; k < parameter_count; k++) {
            ExpressionMeaning extra;
            extra.type = signature(destroying.value()).parameters()[k];
            extra.category = ValueCategory::Prvalue;
            extra.evaluation = Constness::Constant;
            extra.value = size;
            if (type_table[extra.type.unqualified()].kind ==
                Type::Kind::Enumeration)
                extra.value = alignment_of_type(object_type);
            extra.node =
                expression_node(SemanticNode::Kind::Constant, extra, at, 0);
            arguments.append(extra);
        }
        ExpressionMeaning call;
        VTRY_SET(r, call_function(n, at, destroying.value(), arguments, call));
        m = ExpressionMeaning();
        m.type = QualifiedType::make(
            type_table.fundamental(FundamentalType::Void), cv_none);
        m.category = ValueCategory::Prvalue;
        if (!array &&
            tokens.files.behavior.edition >= StandardEdition::Cplusplus20)
            m.evaluation = Constness::Unknown;
        else
            m.evaluation = Constness::NotConstant;
        const NodeOperands release = {.c = call.node,
                                      .computation = deleted.type};
        m.node = expression_node(SemanticNode::Kind::DeleteObject, m, at,
                                 operand.node, 0, 0, &release);
        return AnalysisResult::WellFormed;
    }
    Optional<sema::Declared> destructor;
    if (c)
        VTRY_SET(r, called_destructor(at, *c, destructor));
    if (destructor) {
        ExpressionMeaning target;
        target.type = unqualified;
        target.category = ValueCategory::Lvalue;
        target.evaluation = Constness::NotConstant;
        target.node = expression_node(SemanticNode::Kind::Indirection, target,
                                      at, deleted.node);
        ExpressionMeaning call;
        call.type = QualifiedType::make(
            type_table.fundamental(FundamentalType::Void), cv_none);
        call.category = ValueCategory::Prvalue;
        call.evaluation = Constness::NotConstant;
        destroyed = expression_node(SemanticNode::Kind::Destroy, call, at,
                                    target.node, index_of(destructor).index());
    }
    Optional<sema::Declared> function;
    bool sized = false;
    DeallocationLookup how =
        DeallocationLookup()
            .with(Deallocation::Global, global || incomplete)
            .with(Deallocation::Array, array)
            .with(Deallocation::Cookie, cookie != 0)
            .with(Deallocation::OverAligned, over_aligned)
            .with(Deallocation::UnsizedOnly, incomplete)
            .with(Deallocation::ClassComplete, destroying_virtual);
    VTRY_SET(r, usual_deallocation(n, c, how, function, sized));
    VTRY_SET(r, member_access_allowed(at, function.value(), c));
    OwnedArray<ExpressionMeaning> arguments;
    arguments.append(deleted);
    if (destroying_virtual && function &&
        is_destroying_delete(function_of(index_of(function)))) {
        /* (the call the deleting destructor makes, its tag argument made as
           for a direct call; the delete itself goes through the table) */
        ExpressionMeaning tag;
        tag.type = signature(index_of(function)).parameters()[1];
        tag.category = ValueCategory::Prvalue;
        tag.evaluation = Constness::NotConstant;
        tag.node = expression_node(SemanticNode::Kind::Zero, tag, at);
        arguments.append(tag);
    }
    if (sized)
    /* /11: "If a deallocation function with a parameter of type
           std::size_t is used, the size of the deleted object in a
           single-object delete expression ... is passed as the
           corresponding argument." */
    {
        if (cookie) {
            /* /11: "... or the size of the array plus array allocation
               overhead in an array delete expression" */
            ExpressionMeaning held;
            held.type = QualifiedType::make(
                type_table.fundamental(size_fundamental_type()), cv_none);
            held.category = ValueCategory::Prvalue;
            held.evaluation = Constness::NotConstant;
            ExpressionMeaning bytes = held;
            const SemanticIndex counted =
                expression_node(SemanticNode::Kind::ArrayCount, held, at);
            const NodeOperands counts = {.d = static_cast<uint32_t>(cookie),
                                         .value = size};
            bytes.node = expression_node(SemanticNode::Kind::ArraySize, bytes,
                                         at, counted, 0, 0, &counts);
            arguments.append(bytes);
        } else {
            arguments.append(
                integer_constant(size_fundamental_type(), size, at));
        }
    }
    if (over_aligned) {
        /* [expr.delete]/11: "If a deallocation function with a parameter of
           type std::align_val_t is used, the alignment of the type of the
           deleted object is passed as the corresponding argument." */
        TypeIndex ft = entity_table[function].type.unqualified();
        uint32_t last = type_table[ft].parameter_count;
        if (last > 1 && type_table.parameters(ft)[last - 1] == align_type) {
            ExpressionMeaning a;
            a.type = align_type;
            a.category = ValueCategory::Prvalue;
            a.evaluation = Constness::Constant;
            a.value = alignment_of_type(object_type);
            a.node = expression_node(SemanticNode::Kind::Constant, a, at);
            arguments.append(a);
        }
    }
    ExpressionMeaning call;
    VTRY_SET(r, call_function(n, at, function_of(index_of(function)), arguments,
                              call));
    m = ExpressionMeaning();
    m.type = QualifiedType::make(type_table.fundamental(FundamentalType::Void),
                                 cv_none);
    m.category = ValueCategory::Prvalue;
    if (tokens.files.behavior.edition >= StandardEdition::Cplusplus20)
        m.evaluation = Constness::Unknown;
    else
        m.evaluation = Constness::NotConstant;
    /* /3: "if the static type of the object to be deleted is different
       from its dynamic type ... the static type shall have a virtual
       destructor"; /10 a note: "If the static type of the object to be
       deleted is complete and has a virtual destructor, the deallocation
       function ... is looked up in the dynamic type's virtual
       destructor": [abi:vtable-components] the deleting destructor in the
       slot after the complete object one destroys and deallocates */
    /* (value: DeleteObject's virtual_destructor, the cookie above it) */
    NodeOperands operands = {
        .c = call.node, .computation = deleted.type, .value = cookie << 32};
    if (!array && c && entity_table[*c].details().destructor &&
        entity_table[entity_table[*c].details().destructor].virtual_) {
        /* ... but ::delete's global deallocation function is called here,
           after the complete object destructor */
        operands.value |= 1;
        if (global)
            operands.value ^= 3; /* 1 to 2 */
    }
    uint8_t form = 0;
    if (array)
        form = 1;
    m.node = expression_node(SemanticNode::Kind::DeleteObject, m, at,
                             operand.node, destroyed, form, &operands);
    return AnalysisResult::WellFormed;
}

/*
 * [abi:array-cookies]: "If the element type T has a trivial destructor
 * ([class.dtor]) and the usual (array) deallocation function
 * ([basic.stc.dynamic.deallocation]) function does not take two arguments,
 * then no cookie is required" ... "The size of the array cookie is the
 * maximum of sizeof(std::size_t) and the alignment of the element type".
 * The usual deallocation function takes two arguments when class c's
 * operator delete[] has only that form ([expr.delete]/10: of a class's
 * two, the one without the size is selected; of the global ones, clang
 * selects the unsized one for an array without a cookie).
 */
AnalysisResult SemanticAnalysis::array_cookie(SyntaxRef n,
                                              Optional<sema::Class> c,
                                              QualifiedType element,
                                              bool global, uint64_t &cookie)
{
    cookie = 0;
    if (!c)
        return AnalysisResult::WellFormed;
    bool needed = destroys(c->to_class());
    if (!needed && !global) {
        OwnedArray<sema::Function> set;
        bool in_class = false;
        VTRY(r, allocation_functions(n, AllocationFunction::DeleteArray, c, set,
                                     in_class));
        QualifiedType size_type = QualifiedType::make(
            type_table.fundamental(size_fundamental_type()), cv_none);
        bool unsized = false, sized = false;
        for (sema::Function f : set) {
            TypeIndex ft = entity_table[f].type.unqualified();
            if (type_table[ft].variadic)
                continue;
            if (type_table[ft].parameter_count == 1)
                unsized = true;
            else if (type_table[ft].parameter_count == 2 &&
                     type_table.parameters(ft)[1] == size_type)
                sized = true;
        }
        needed = in_class && sized && !unsized;
    }
    if (needed) {
        cookie = 8;
        if (tokens.files.behavior.array_cookie_has_element_size)
            cookie = 16;
        common::keep_max(cookie, alignment_of_type(element));
    }
    return AnalysisResult::WellFormed;
}

/*
 * The usual deallocation function a delete-expression of an object of
 * class c (0: not a class) calls, ::delete when global, delete[] when
 * array; sized when it takes the size.
 */
AnalysisResult SemanticAnalysis::usual_deallocation(
    SyntaxRef n, Optional<sema::Class> c, DeallocationLookup how,
    Optional<sema::Declared> &function, bool &is_sized)
{
    bool array = how.has(Deallocation::Array);
    /* /9: "When the keyword delete in a delete-expression is preceded by
       the unary :: operator, the deallocation function's name is looked up
       in global scope.  Otherwise, the lookup considers class-specific
       deallocation functions ([class.free]).  If no class-specific
       deallocation function is found, the deallocation function's name is
       looked up in global scope." */
    AllocationFunction kind = AllocationFunction::Delete;
    if (array)
        kind = AllocationFunction::DeleteArray;
    OwnedArray<sema::Function> set;
    bool in_class = false;
    Optional<sema::Scope> scope = optional_scope(index_of(c));
    if (how.has(Deallocation::Global))
        scope = {};
    VTRY(r,
         allocation_functions(n, kind, class_or_none(index_of(scope)), set,
                              in_class, how.has(Deallocation::ClassComplete)));
    /* [basic.stc.dynamic.deallocation]/3: "A usual deallocation function
       is a deallocation function whose parameters after the first are ...
       optionally, a parameter of type std::size_t" (the other forms are
       not declared: see implicit_allocation_functions) */
    QualifiedType size_type = QualifiedType::make(
        type_table.fundamental(size_fundamental_type()), cv_none);
    Optional<sema::Function> unsized = {};
    Optional<sema::Function> sized = {};
    bool other = false;
    /* a destroying delete's first parameter is the class, not void*
       ([basic.stc.dynamic.deallocation]/2): not followed */
    bool all_void_first = true;
    /* ([expr.delete]/6, [expr.new]/28: a destroying operator delete is no
       usual deallocation function of a new-expression; a deleting
       destructor's own choice is above) */
    const bool skip_destroying = !how.has(Deallocation::ClassComplete);
    for (sema::Function f : set) {
        if (skip_destroying && is_destroying_delete(function_of(f)))
            continue;
        const sema::FunctionType ft = signature(f);
        CheckedSpan<const QualifiedType> parameters = signature(f).parameters();
        bool void_pointer = false;
        if (ft.parameter_count() && parameters[0].unqualified() &&
            type_table[parameters[0].unqualified()].kind ==
                Type::Kind::Pointer) {
            const struct Type &pointee =
                type_table[type_table[parameters[0].unqualified()]
                               .operand.unqualified()];
            void_pointer = pointee.kind == Type::Kind::Fundamental &&
                           pointee.fundamental == FundamentalType::Void;
        }
        if (!void_pointer)
            all_void_first = false;
    }
    /* [expr.delete]/10: "If the type has new-extended alignment, a function
       with a parameter of type std::align_val_t is preferred; otherwise a
       function without such a parameter is preferred. If exactly one
       preferred function is found, that function is selected. If no
       preferred function is found, all non-preferred functions are
       considered." */
    QualifiedType align_type;
    bool have_align = align_val_type(align_type);
    for (int pass = 0; pass < 2; pass++) {
        unsized = {};
        sized = {};
        other = false;
        bool any = false;
        for (sema::Function f : set) {
            if (skip_destroying && is_destroying_delete(function_of(f)))
                continue;
            const sema::FunctionType ft = signature(f);
            CheckedSpan<const QualifiedType> parameters =
                signature(f).parameters();
            uint32_t count = ft.parameter_count();
            bool has_align =
                have_align && count >= 2 && parameters[count - 1] == align_type;
            bool preferred = has_align == how.has(Deallocation::OverAligned);
            if (pass == 0 && !preferred)
                continue;
            if (pass == 1 && preferred)
                continue;
            any = true;
            if (has_align)
                count--;
            if (ft.variadic())
                other = true;
            else if (count == 1)
                unsized = f;
            else if (count == 2 && parameters[1] == size_type)
                sized = f;
            else
                other = true;
        }
        if (pass == 0 && (unsized || sized))
            break;
        if (pass == 1 && !any) {
            unsized = {};
            sized = {};
        }
    }
    if (how.has(Deallocation::ClassComplete) && in_class && other && !unsized &&
        !sized)
        /* a class's deallocation functions that are not all usual ones:
           clang's ambiguities ("multiple suitable 'operator delete'") are
           not followed */
        return not_supported_because(
            n, "class.dtor",
            "an ambiguous or unfollowed choice of member operator delete");
    /* [expr.delete]/10: "If deallocation function lookup finds more than
       one usual deallocation function, the function to be called is
       selected as follows: ... If exactly one function remains, that
       function is selected ... If the deallocation functions have class
       scope, the one without a parameter of type std::size_t is selected.
       If the type is complete and if, for an array delete expression only,
       the operand is a pointer to a class type with a non-trivial
       destructor or a (possibly multi-dimensional) array thereof, the
       function with a parameter of type std::size_t is selected.
       Otherwise, it is unspecified whether a deallocation function with a
       parameter of type std::size_t is selected."  [impl.clang] As clang: the
       sized one for a single object and an array with a cookie, the unsized one
       for another array. */
    function = {};
    if (unsized)
        function = sema::Declared(unsized.value());
    if (!how.has(Deallocation::UnsizedOnly) &&
        (!unsized ||
         (sized && !in_class && (!array || how.has(Deallocation::Cookie))))) {
        function = {};
        if (sized)
            function = sema::Declared(sized.value());
    }
    is_sized = function && sized && function.value() == sized.value();
    /* [class.dtor]/13, [expr.delete]/6: a deleting destructor of a class with
       a destroying operator delete calls that function in place of the
       destructor and the deallocation function ([abi:mangling-special-ctor-dtor]
       D0, as clang: [impl.clang]) */
    if (!function && in_class && how.has(Deallocation::ClassComplete)) {
        for (sema::Function f : set) {
            const sema::FunctionType ft = signature(f);
            if (ft.parameter_count() == 2 &&
                destroying_delete_tag(signature(f).parameters()[1])) {
                if (entity_table[f].enclosing != c->scope() &&
                    !accessible_named_in(*c,
                                         entity_table[f].enclosing.to_class(),
                                         Access::Public))
                    /* a base class's: the conversion of the first argument
                       to the base and its access are not followed */
                    return not_supported_because(
                        n, "expr.delete",
                        "a destroying operator delete inherited from a base "
                        "class");
                function = declared_or_none(f);
                is_sized = false;
                return AnalysisResult::WellFormed;
            }
        }
    }
    if (!function && in_class && !how.has(Deallocation::AtDefinition) &&
        all_void_first) {
        if (how.has(Deallocation::NoneIsFine))
            return AnalysisResult::WellFormed;
        /* [expr.delete]/9 finds the class's deallocation functions, and
           none is usual ([basic.stc.dynamic.deallocation]/2): clang's "no
           suitable member 'operator delete' in 'C'" */
        return ill_formed(n, "no suitable member 'operator delete'",
                          "expr.delete");
    }
    if (!function && all_void_first) {
        if (how.has(Deallocation::NoneIsFine))
            return AnalysisResult::WellFormed;
        return ill_formed(n, "no deallocation function can be selected",
                          "expr.delete");
    }
    if (!function)
        return not_supported_because(
            n, "expr.delete",
            "a delete with no destroying deallocation function selected");
    return AnalysisResult::WellFormed;
}

} // namespace cplusplus
