/*
 * class.cpp: sema::Class, one class ([class]): what its members and bases
 * determine.
 */
#include <algorithm>

#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"
#include "frontend/cplusplus/sema/class.h"

namespace cplusplus::sema
{

bool Class::empty() const
{
    const SemanticAnalysis &analysis = current_analysis();
    if (is_union() || dynamic() || has_virtual_bases())
        return false;
    for (sema::Field field : data_members()) {
        const Entity &m = analysis.entity_table[field];
        /* [impl.clang] a [[no_unique_address]] member of an empty class
           type leaves the class empty (clang's CXXRecordDecl::isEmpty,
           whatever the class's size; libc++'s _LIBCPP_COMPRESSED_ELEMENT
           and __is_empty of __map_value_compare<K, V, less<K>>) */
        if (m.no_unique_address && !m.bit_field) {
            Optional<Class> of = analysis.as_class(m.type);
            if (of && of->empty())
                continue;
        }
        if (!m.bit_field || m.details().bit_width)
            return false;
    }
    return std::ranges::all_of(base_classes(),
                               [](Class base) { return base.empty(); });
}

bool Class::polymorphic() const
{
    const SemanticAnalysis &analysis = current_analysis();
    if (Optional<const DynamicClass &> d =
            analysis.dynamic_of(analysis.class_of(id)))
        if (d->slot_count)
            return true;
    return std::ranges::any_of(base_classes(),
                               [](Class base) { return base.polymorphic(); });
}

bool Class::has_virtual_destructor() const
{
    const SemanticAnalysis &analysis = current_analysis();
    if (destructor() && analysis.entity_table[destructor()].virtual_)
        return true;
    return std::ranges::any_of(base_classes(), [](Class base) {
        return base.has_virtual_destructor();
    });
}

bool Class::derives_from(Class base) const
{
    return std::ranges::any_of(base_classes(), [base](Class direct) {
        return direct == base || direct.derives_from(base);
    });
}

} // namespace cplusplus::sema
