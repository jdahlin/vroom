/*
 * delete-expression.cpp: [expr.delete] Delete.
 *
 *     delete-expression:
 *         ::_opt delete cast-expression
 *         ::_opt delete [ ] cast-expression
 */
#include "../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"

namespace cplusplus
{

/*
 * [expr.delete]/1: "Whenever the delete keyword is immediately followed by
 * empty square brackets, it shall be interpreted as the second
 * alternative."  A '[' with anything in it begins the operand (a
 * lambda-expression).
 */
node_index parser::delete_expression()
{
    size_t mark = begin_node();
    token_index first = position;
    accept(preprocessing_op_or_punc::COLON_COLON);
    add_token(); /* delete */
    if (at(preprocessing_op_or_punc::LEFT_BRACKET) &&
        at(preprocessing_op_or_punc::RIGHT_BRACKET, 1)) {
        add_token();
        add_token();
    }
    cast_expression();
    if (failed())
        return 0;
    return finish_node(syntax_kind::delete_expression, mark, first);
}

/* ---- semantic analysis ---- */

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
analysis_result semantic_analysis::delete_expression(DeleteExpression n,
                                                     expression_meaning &m)
{
    token_index at = n.first_token();
    uint32_t count = n.size();
    uint32_t i = 0;
    bool global = false;
    if (n[0].is_token() &&
        tokens[n[0].token()].kind == token_kind::operator_or_punctuator) {
        global = true;
        i++;
    }
    i++; /* delete */
    if (count < i + 1)
        return not_supported_because(n, "expr.delete",
                                     "a delete-expression with no operand");
    /* delete [ ] cast-expression */
    bool array = count - i == 3;
    expression_meaning operand;
    VTRY(r, expression(n[count - 1], operand));
    if (type_table[operand.type.unqualified()].kind == type_kind::class_type) {
        /* /1: "the class type shall have a single non-explicit conversion
           function to a pointer to object type"; /2: "the operand is
           converted to a pointer type by calling the above-mentioned
           conversion function" */
        entity_index cls = type_table[operand.type.unqualified()].entity;
        require_complete(cls);
        owned_array<entity_index> functions, templates;
        qualified_type to;
        unsigned pointers = 0;
        bool followed = visible_conversion_functions(cls, functions, templates);
        /* (an explicit conversion function template is none of /1's) */
        for (entity_index held : templates) {
            owned_array<template_ref> group;
            function_template_overloads(held, group);
            for (template_ref g : group)
                if (!entity_table[function_templates[g].entity].explicit_)
                    followed = false;
        }
        if (followed)
            for (entity_index f : functions) {
                if (entity_table[f].explicit_)
                    continue;
                qualified_type result = conversion_function_result(f).type;
                if (type_table[result.unqualified()].kind != type_kind::pointer)
                    continue;
                qualified_type target =
                    qualified_type::make(result.unqualified(), cv_none);
                if (!pointers) {
                    to = target;
                    pointers = 1;
                } else if (to != target) {
                    pointers++;
                }
            }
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
    const struct type &pointer = type_table[operand.type.unqualified()];
    if (pointer.kind != type_kind::pointer)
        return ill_formed(n,
                          "the operand shall be of pointer to object type or "
                          "of class type",
                          "expr.delete");
    qualified_type object_type = pointer.operand;
    const struct type &object = type_table[object_type.unqualified()];
    if (object.kind == type_kind::function)
        return ill_formed(n,
                          "the operand shall be of pointer to object type or "
                          "of class type",
                          "expr.delete");
    if (object.kind == type_kind::fundamental &&
        object.fundamental == fundamental_type::void_)
        /* clang: a warning, "cannot delete expression with pointer-to-'void'
           type" */
        return not_supported_because(n, "expr.delete",
                                     "a delete of a pointer to void");
    entity_index c = 0;
    bool incomplete = false;
    if (object.kind == type_kind::class_type) {
        c = object.entity;
        require_complete(c);
        if (entity_table[c].kind != entity_kind::class_type ||
            !entity_table[c].details().size) {
            /* /5: "If the object being deleted has incomplete class type at
               the point of deletion and the complete class has a
               non-trivial destructor or a deallocation function, the
               behavior is undefined."  Otherwise it is well-formed: call the
               unsized global deallocation function with no destructor. */
            incomplete = true;
            c = 0;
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
        tokens.files.behavior.has(language_feature::aligned_allocation);
    qualified_type align_type;
    if (!incomplete && alignment_of_type(object_type) > 16 &&
        (!over_aligned || !align_val_type(align_type) ||
         (c && entity_table[c].details().destructor &&
          entity_table[entity_table[c].details().destructor].virtual_)))
        return not_supported_because(n, "expr.delete",
                                     "an over-aligned delete without aligned "
                                     "deallocation or with virtual dtor");
    /* the operand's value, which the destructor and the deallocation
       function are given; /11 (a note): "Any cv-qualifiers in the type of
       the deleted object are ignored when forming this argument." */
    qualified_type unqualified =
        qualified_type::make(object_type.unqualified(), cv_none);
    expression_meaning deleted;
    deleted.type =
        qualified_type::make(type_table.pointer_to(unqualified), cv_none);
    deleted.category = value_category::prvalue;
    deleted.evaluation = constness::not_constant;
    deleted.node = expression_node(semantic_kind::allocated, deleted, at);
    uint32_t destroyed = 0;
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
    entity_index destroying = 0;
    if (c && !global && !array) {
        owned_array<entity_index> set;
        bool in_class = false;
        VTRY_SET(r, allocation_functions(n, allocation_function::delete_, c,
                                         set, in_class));
        for (entity_index f : set) {
            const struct type &ft =
                type_table[entity_table[f].type.unqualified()];
            if (in_class && ft.parameter_count == 2 &&
                destroying_delete_tag(type_table.parameters(
                    entity_table[f].type.unqualified())[1]))
                destroying = f;
        }
        if (destroying && entity_table[destroying].enclosing != c)
            /* a base class's: the first argument's conversion to the
               base and its access are not followed */
            return not_supported_because(
                n, "expr.delete",
                "a destroying operator delete inherited from a base class");
        if (destroying && entity_table[c].details().destructor &&
            entity_table[entity_table[c].details().destructor].virtual_)
            /* the deleting destructor would call it */
            return not_supported_because(
                n, "expr.delete",
                "a destroying operator delete with a virtual destructor");
    }
    if (destroying) {
        expression_meaning tag;
        tag.type = type_table.parameters(
            entity_table[destroying].type.unqualified())[1];
        tag.category = value_category::prvalue;
        tag.evaluation = constness::not_constant;
        tag.node = expression_node(semantic_kind::zero, tag, at);
        owned_array<expression_meaning> arguments;
        arguments.append(deleted);
        arguments.append(tag);
        expression_meaning call;
        VTRY_SET(r, call_function(n, at, destroying, arguments, call));
        m = expression_meaning();
        m.type = qualified_type::make(
            type_table.fundamental(fundamental_type::void_), cv_none);
        m.category = value_category::prvalue;
        m.evaluation = constness::not_constant;
        m.node = expression_node(semantic_kind::delete_object, m, at,
                                 operand.node, 0);
        semantics[m.node].c = call.node;
        semantics[m.node].computation = deleted.type;
        return analysis_result::well_formed;
    }
    if (c && destroys(c)) {
        entity_index destructor = entity_table[c].details().destructor;
        if (!destructor)
            return not_supported_because(
                n, "expr.delete",
                "a delete of a class that needs destruction but has no "
                "destructor entity");
        VTRY_SET(r, deleted_use(at, destructor));
        expression_meaning target;
        target.type = unqualified;
        target.category = value_category::lvalue;
        target.evaluation = constness::not_constant;
        target.node = expression_node(semantic_kind::indirection, target, at,
                                      deleted.node);
        expression_meaning call;
        call.type = qualified_type::make(
            type_table.fundamental(fundamental_type::void_), cv_none);
        call.category = value_category::prvalue;
        call.evaluation = constness::not_constant;
        destroyed = expression_node(semantic_kind::destroy, call, at,
                                    target.node, destructor.index());
    }
    entity_index function = 0;
    bool sized = false;
    DeallocationLookup how =
        DeallocationLookup()
            .with(Deallocation::global, global || incomplete)
            .with(Deallocation::array, array)
            .with(Deallocation::cookie, cookie != 0)
            .with(Deallocation::over_aligned, over_aligned)
            .with(Deallocation::unsized_only, incomplete);
    VTRY_SET(r, usual_deallocation(n, c, how, function, sized));
    owned_array<expression_meaning> arguments;
    arguments.append(deleted);
    if (sized)
    /* /11: "If a deallocation function with a parameter of type
           std::size_t is used, the size of the deleted object in a
           single-object delete expression ... is passed as the
           corresponding argument." */
    {
        if (cookie) {
            /* /11: "... or the size of the array plus array allocation
               overhead in an array delete expression" */
            expression_meaning held;
            held.type = qualified_type::make(
                type_table.fundamental(fundamental_type::unsigned_long_int),
                cv_none);
            held.category = value_category::prvalue;
            held.evaluation = constness::not_constant;
            expression_meaning bytes = held;
            bytes.node = expression_node(
                semantic_kind::array_size, bytes, at,
                expression_node(semantic_kind::array_count, held, at));
            semantics[bytes.node].value = size;
            semantics[bytes.node].d = static_cast<uint32_t>(cookie);
            arguments.append(bytes);
        } else {
            arguments.append(integer_constant(
                fundamental_type::unsigned_long_int, size, at));
        }
    }
    if (over_aligned) {
        /* [expr.delete]/11: "If a deallocation function with a parameter of
           type std::align_val_t is used, the alignment of the type of the
           deleted object is passed as the corresponding argument." */
        type_index ft = entity_table[function].type.unqualified();
        uint32_t last = type_table[ft].parameter_count;
        if (last > 1 && type_table.parameters(ft)[last - 1] == align_type) {
            expression_meaning a;
            a.type = align_type;
            a.category = value_category::prvalue;
            a.evaluation = constness::constant;
            a.value = alignment_of_type(object_type);
            a.node = expression_node(semantic_kind::constant, a, at);
            arguments.append(a);
        }
    }
    expression_meaning call;
    VTRY_SET(r, call_function(n, at, function, arguments, call));
    m = expression_meaning();
    m.type = qualified_type::make(
        type_table.fundamental(fundamental_type::void_), cv_none);
    m.category = value_category::prvalue;
    m.evaluation = constness::not_constant;
    m.node = expression_node(semantic_kind::delete_object, m, at, operand.node,
                             destroyed);
    semantics[m.node].c = call.node;
    semantics[m.node].computation = deleted.type;
    /* /3: "if the static type of the object to be deleted is different
       from its dynamic type ... the static type shall have a virtual
       destructor"; /10 a note: "If the static type of the object to be
       deleted is complete and has a virtual destructor, the deallocation
       function ... is looked up in the dynamic type's virtual
       destructor": [abi:vtable-components] the deleting destructor in the
       slot after the complete object one destroys and deallocates */
    if (!array && c && entity_table[c].details().destructor &&
        entity_table[entity_table[c].details().destructor].virtual_)
        semantics[m.node].value = 1;
    semantics[m.node].d = static_cast<uint32_t>(cookie);
    return analysis_result::well_formed;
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
analysis_result semantic_analysis::array_cookie(SyntaxRef n, entity_index c,
                                                qualified_type element,
                                                bool global, uint64_t &cookie)
{
    cookie = 0;
    if (!c)
        return analysis_result::well_formed;
    bool needed = destroys(c);
    if (!needed && !global) {
        owned_array<entity_index> set;
        bool in_class = false;
        VTRY(r, allocation_functions(n, allocation_function::delete_array, c,
                                     set, in_class));
        qualified_type size_type = qualified_type::make(
            type_table.fundamental(fundamental_type::unsigned_long_int),
            cv_none);
        bool unsized = false, sized = false;
        for (entity_index f : set) {
            type_index ft = entity_table[f].type.unqualified();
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
        if (alignment_of_type(element) > cookie)
            cookie = alignment_of_type(element);
    }
    return analysis_result::well_formed;
}

/*
 * The usual deallocation function a delete-expression of an object of
 * class c (0: not a class) calls, ::delete when global, delete[] when
 * array; sized when it takes the size.
 */
analysis_result semantic_analysis::usual_deallocation(SyntaxRef n,
                                                      entity_index c,
                                                      DeallocationLookup how,
                                                      entity_index &function,
                                                      bool &is_sized)
{
    bool array = how.has(Deallocation::array);
    /* /9: "When the keyword delete in a delete-expression is preceded by
       the unary :: operator, the deallocation function's name is looked up
       in global scope.  Otherwise, the lookup considers class-specific
       deallocation functions ([class.free]).  If no class-specific
       deallocation function is found, the deallocation function's name is
       looked up in global scope." */
    allocation_function kind = allocation_function::delete_;
    if (array)
        kind = allocation_function::delete_array;
    owned_array<entity_index> set;
    bool in_class = false;
    entity_index scope = c;
    if (how.has(Deallocation::global))
        scope = 0;
    VTRY(r, allocation_functions(n, kind, scope, set, in_class,
                                 how.has(Deallocation::class_complete)));
    /* [basic.stc.dynamic.deallocation]/3: "A usual deallocation function
       is a deallocation function whose parameters after the first are ...
       optionally, a parameter of type std::size_t" (the other forms are
       not declared: see implicit_allocation_functions) */
    qualified_type size_type = qualified_type::make(
        type_table.fundamental(fundamental_type::unsigned_long_int), cv_none);
    entity_index unsized = 0, sized = 0;
    bool other = false;
    /* a destroying delete's first parameter is the class, not void*
       ([basic.stc.dynamic.deallocation]/2): not followed */
    bool all_void_first = true;
    for (entity_index f : set) {
        const struct type &ft = type_table[entity_table[f].type.unqualified()];
        checked_span<const qualified_type> parameters =
            type_table.parameters(entity_table[f].type.unqualified());
        bool void_pointer = false;
        if (ft.parameter_count && parameters[0].unqualified() &&
            type_table[parameters[0].unqualified()].kind ==
                type_kind::pointer) {
            const struct type &pointee =
                type_table[type_table[parameters[0].unqualified()]
                               .operand.unqualified()];
            void_pointer = pointee.kind == type_kind::fundamental &&
                           pointee.fundamental == fundamental_type::void_;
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
    qualified_type align_type;
    bool have_align = align_val_type(align_type);
    for (int pass = 0; pass < 2; pass++) {
        unsized = sized = 0;
        other = false;
        bool any = false;
        for (entity_index f : set) {
            const struct type &ft =
                type_table[entity_table[f].type.unqualified()];
            checked_span<const qualified_type> parameters =
                type_table.parameters(entity_table[f].type.unqualified());
            uint32_t count = ft.parameter_count;
            bool has_align =
                have_align && count >= 2 && parameters[count - 1] == align_type;
            bool preferred = has_align == how.has(Deallocation::over_aligned);
            if (pass == 0 && !preferred)
                continue;
            if (pass == 1 && preferred)
                continue;
            any = true;
            if (has_align)
                count--;
            if (ft.variadic)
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
            unsized = sized = 0;
        }
    }
    if (how.has(Deallocation::class_complete) && in_class && other &&
        !unsized && !sized)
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
    function = unsized;
    if (!how.has(Deallocation::unsized_only) &&
        (!unsized ||
         (sized && !in_class && (!array || how.has(Deallocation::cookie)))))
        function = sized;
    is_sized = function && function == sized;
    if (!function && in_class && !how.has(Deallocation::at_definition) &&
        all_void_first)
        /* [expr.delete]/9 finds the class's deallocation functions, and
           none is usual ([basic.stc.dynamic.deallocation]/2): clang's "no
           suitable member 'operator delete' in 'C'" */
        return ill_formed(n, "no suitable member 'operator delete'",
                          "expr.delete");
    if (!function && all_void_first)
        return ill_formed(n, "no deallocation function can be selected",
                          "expr.delete");
    if (!function)
        return not_supported_because(
            n, "expr.delete",
            "a delete with no destroying deallocation function selected");
    return analysis_result::well_formed;
}

} // namespace cplusplus
