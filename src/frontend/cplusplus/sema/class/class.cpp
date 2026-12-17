/*
 * class.cpp: sema::Class, one class ([class]): what its members and bases
 * determine.
 */
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"
#include "frontend/cplusplus/sema/class.h"

namespace cplusplus::sema
{

bool Class::empty(const SemanticAnalysis &analysis) const
{
    if (is_union(analysis) || dynamic(analysis) || has_virtual_bases(analysis))
        return false;
    for (sema::Field field : data_members(analysis)) {
        const Entity &m = analysis.entity_table[field];
        /* [impl.clang] a [[no_unique_address]] member of an empty class
           type leaves the class empty (clang's CXXRecordDecl::isEmpty,
           whatever the class's size; libc++'s _LIBCPP_COMPRESSED_ELEMENT
           and __is_empty of __map_value_compare<K, V, less<K>>) */
        if (m.no_unique_address && !m.bit_field) {
            Optional<Class> of = analysis.as_class(m.type);
            if (of && of->empty(analysis))
                continue;
        }
        if (!m.bit_field || m.details().bit_width)
            return false;
    }
    for (Class base : base_classes(analysis))
        if (!base.empty(analysis))
            return false;
    return true;
}

bool Class::polymorphic(const SemanticAnalysis &analysis) const
{
    if (Optional<const DynamicClass &> d = analysis.dynamic_of(id))
        if (d->slot_count)
            return true;
    for (Class base : base_classes(analysis))
        if (base.polymorphic(analysis))
            return true;
    return false;
}

bool Class::has_virtual_destructor(const SemanticAnalysis &analysis) const
{
    if (destructor(analysis) &&
        analysis.entity_table[destructor(analysis)].virtual_)
        return true;
    for (Class base : base_classes(analysis))
        if (base.has_virtual_destructor(analysis))
            return true;
    return false;
}

bool Class::derives_from(const SemanticAnalysis &analysis, Class base) const
{
    for (Class direct : base_classes(analysis))
        if (direct == base || direct.derives_from(analysis, base))
            return true;
    return false;
}

} // namespace cplusplus::sema
