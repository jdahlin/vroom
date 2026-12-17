/*
 * builtin-invoke.cpp: [ext:clang_builtin_functions] __builtin_invoke (f,
 * args...) (clang's Builtins.td; libc++'s std::invoke is written with it
 * when __has_builtin says it exists): [func.require]/1's INVOKE, "Define
 * INVOKE(f, t1, t2, ..., tN) as follows:
 *   (1.1) (t1.*f)(t2, ..., tN) when f is a pointer to a member function of
 *         a class T and is_base_of_v<T, remove_reference_t<decltype(t1)>>
 *         is true;
 *   (1.4) t1.*f when N == 1 and f is a pointer to data member of a class T
 *         and is_base_of_v<T, remove_reference_t<decltype(t1)>> is true;
 *   (1.6) ((*t1).*f)(t2, ..., tN) when f is a pointer to a member function
 *         of a class T and t1 does not satisfy the previous two items;
 *   (1.7) (*t1).*f when N == 1 and f is a pointer to data member of a
 *         class T and t1 does not satisfy the previous two items;
 *   (1.8) f(t1, t2, ..., tN) in all other cases."
 * The call is analysed as the expression it stands for, so the result type,
 * value category and noexcept-ness are that expression's, and an INVOKE of
 * the arguments that is ill-formed is an error where clang's is (a
 * substitution failure in a template argument).
 */
#include "../../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"

namespace cplusplus
{

/* the expression a __builtin_invoke call stands for, of the arguments'
   meanings ops (the callable first) */
AnalysisResult
SemanticAnalysis::builtin_invoke(SyntaxRef n, sema::Function called,
                                 const OwnedArray<SyntaxElement> &written,
                                 const OwnedArray<ExpressionMeaning> &ops,
                                 ExpressionMeaning &m)
{
    if (ops.empty())
        return ill_formed(n,
                          "__builtin_invoke takes the callable and its "
                          "arguments",
                          "ext.clang");
    ExpressionMeaning f = ops[0];
    /* the arguments after the callable (and the object of a member
       pointer) */
    size_t skip = 1;
    OwnedArray<SyntaxElement> rest_syntax;
    OwnedArray<ExpressionMeaning> rest;
    QualifiedType t = f.type;
    if (is_member_pointer(t)) {
        if (ops.size() < 2)
            return ill_formed(n,
                              "__builtin_invoke of a pointer to member takes "
                              "an object",
                              "ext.clang");
        skip = 2;
        ExpressionMeaning object = ops[1];
        const struct Type pointer = type_table[t.unqualified()];
        bool function = type_table[pointer.operand.unqualified()].kind ==
                        Type::Kind::Function;
        if (!function && ops.size() != 2)
            return ill_formed(n,
                              "__builtin_invoke of a pointer to data member "
                              "takes the object alone",
                              "ext.clang");
        /* the object is of the member's class or a class derived from it
           (1.1, 1.4): .*; a pointer to one (1.6, 1.7): ->*; anything else
           that is a class is no object of the class */
        bool arrow = true;
        /* (1.2, 1.5): a std::reference_wrapper stands for t1.get(), here
           its conversion to that reference */
        if (type_table[object.type.unqualified()].kind ==
            Type::Kind::ClassType) {
            const sema::Class c =
                class_of(type_table[object.type.unqualified()].entity);
            uint32_t made = entity_table[c].instantiation.number();
            if (made && c != pointer.entity && named(c, "reference_wrapper") &&
                has_conversion_functions(c) &&
                specialization_argument_count(c) == 1 &&
                !base_subobjects(c, declared_or_none(pointer.entity))) {
                QualifiedType referred =
                    specialization_template_argument(c, 0).type;
                QualifiedType to = QualifiedType::make(
                    type_table.lvalue_reference_to(referred), cv_none);
                VTRY(bound, reference_binding(n, object, to));
            }
        }
        const struct Type &own = type_table[object.type.unqualified()];
        if (own.kind == Type::Kind::ClassType) {
            arrow = false;
            if (own.entity != pointer.entity &&
                !base_subobjects(class_of(own.entity),
                                 declared_or_none(pointer.entity))) {
                /* (1.3, 1.7): any other class is dereferenced, (*t1).*f
                   (a std::unique_ptr) */
                OwnedArray<SyntaxElement> operand_syntax;
                operand_syntax.append(written[1]);
                OwnedArray<ExpressionMeaning> operands;
                operands.append(object);
                ExpressionMeaning pointee;
                bool handled = false;
                VTRY(dereferenced,
                     overloaded_operator(
                         n, first_element(n.elements(1)).token(),
                         PreprocessingOpOrPunc::Star, false, operand_syntax,
                         operands, handled, pointee));
                if (!handled)
                    return not_supported_builtin(
                        n, "ext.clang", called,
                        "with an object that is not of the member's class");
                object = pointee;
            }
        }
        ExpressionMeaning access;
        VTRY(r, member_pointer_operator(n, n.first_token(), arrow, object, f,
                                        access));
        if (!function) {
            m = access;
            return AnalysisResult::WellFormed;
        }
        for (size_t i = skip; i < ops.size(); i++) {
            rest.append(ops[i]);
            if (i < written.size())
                rest_syntax.append(written[i]);
        }
        return call_with(n, access, access.type, {}, {}, rest_syntax, rest, m);
    }
    if (type_table[t.unqualified()].kind == Type::Kind::ClassType) {
        OwnedArray<SyntaxElement> operand_syntax;
        for (SyntaxElement a : written)
            operand_syntax.append(a);
        OwnedArray<ExpressionMeaning> operands;
        for (const ExpressionMeaning &e : ops)
            operands.append(e);
        bool handled = false;
        VTRY(r,
             overloaded_operator(n, first_element(n.elements(1)).token(),
                                 PreprocessingOpOrPunc::LeftParenthesis, false,
                                 operand_syntax, operands, handled, m));
        if (handled)
            return AnalysisResult::WellFormed;
        /* ([over.call.object]/3: else the function a surrogate converts to) */
        f = operands[0];
        if (class_operand(f))
            return ill_formed(n,
                              "the first argument of __builtin_invoke is not "
                              "callable",
                              "ext.clang");
    }
    QualifiedType function_type = f.type;
    if (type_table[f.type.unqualified()].kind != Type::Kind::Function ||
        f.category != ValueCategory::Lvalue) {
        VTRY(r, operand_value(n, f));
        const struct Type pointer = type_table[f.type.unqualified()];
        if (pointer.kind != Type::Kind::Pointer ||
            type_table[pointer.operand.unqualified()].kind !=
                Type::Kind::Function) {
            /* (an enumeration is no callable: its call is ill-formed,
               a substitution failure in __invoke_of's SFINAE context, as
               std::async(std::launch, F) tries async(F&&, Args&&...)) */
            if (fundamental_of(f.type) == FundamentalType::None &&
                !is_pointer(f.type) &&
                type_table[f.type.unqualified()].kind !=
                    Type::Kind::Enumeration)
                return not_supported_builtin(n, "ext.clang", called,
                                             "of a callable of this type");
            return ill_formed(n,
                              "the first argument of __builtin_invoke is not "
                              "callable",
                              "ext.clang");
        }
        function_type = pointer.operand;
    }
    for (size_t i = 1; i < ops.size(); i++) {
        rest.append(ops[i]);
        if (i < written.size())
            rest_syntax.append(written[i]);
    }
    return call_with(n, f, function_type, {}, {}, rest_syntax, rest, m);
}

} // namespace cplusplus
