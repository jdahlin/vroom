/*
 * objective-c.cpp: [ext:clang_objective_c] what Objective-C++ adds to C++.
 *
 *     declaration:
 *         clang-objective-c-interface
 *
 *     clang-objective-c-interface:
 *         @ interface identifier @ end
 *         @ interface identifier ; @ end
 *
 * A class with a superclass, protocols, instance variables, properties or
 * methods is not parsed: an error that says so.
 */
module;

#include <stdint.h>
#include <stddef.h>
#include <string.h>

module cplusplus;

import :internal;

extern "C++" {

namespace cplusplus
{

NodeIndex Parser::clang_objective_c_interface()
{
    size_t mark = begin_node();
    TokenIndex first = position;
    add_token(); /* @ */
    if (at_end() || !spelled("interface"))
        return expected("'interface' after '@': no other Objective-C "
                        "declaration is supported",
                        "ext.clang");
    add_token();
    if (!at_identifier(0))
        return expected("the name of the Objective-C class", "ext.clang");
    /* (a type-name from here on) */
    names.declare(tokens.identifier(position), NameKind::TypeName);
    add_token();
    (void)accept(PreprocessingOpOrPunc::Semicolon);
    bool ends = !at_end() && spelled("@");
    if (ends) {
        add_token();
        ends = !at_end() && spelled("end");
    }
    if (!ends)
        return expected("'@end': an Objective-C class with a superclass or "
                        "members is not supported",
                        "ext.clang");
    add_token();
    return finish_node(SyntaxKind::ClangObjectiveCInterface, mark, first);
}

} // namespace cplusplus
} // extern "C++"
