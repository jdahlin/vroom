/* typeinfo-plan.cpp: what a std::type_info object is (typeinfo-plan.h) */
#include "frontend/cplusplus/vtable-layout.h"
#include "frontend/cplusplus/typeinfo-plan.h"

namespace cplusplus
{

/* [abi:rtti]: the flags of a __vmi_class_type_info and of one of its bases
   ([impl.clang]: clang's ComputeVMIClassTypeInfoFlags) */
namespace
{
constexpr uint32_t vmi_non_diamond_repeat = 1, vmi_diamond_shaped = 2;
constexpr uint32_t base_virtual = 1, base_public = 2;

struct SeenBases {
    OwnedArray<EntityIndex> direct, virtual_;
    static bool has(const OwnedArray<EntityIndex> &a, EntityIndex e)
    {
        for (EntityIndex s : a)
            if (s == e)
                return true;
        return false;
    }
};

uint32_t vmi_flags(const SemanticAnalysis &analysis, sema::Base base,
                   SeenBases &seen)
{
    const Entity &b = analysis.entity_table[base];
    EntityIndex of = analysis.type_table[b.type.unqualified()].entity;
    uint32_t flags = 0;
    if (b.virtual_base) {
        if (SeenBases::has(seen.virtual_, of))
            flags |= vmi_diamond_shaped;
        else {
            seen.virtual_.append(of);
            if (SeenBases::has(seen.direct, of))
                flags |= vmi_non_diamond_repeat;
        }
    } else {
        if (SeenBases::has(seen.direct, of))
            flags |= vmi_non_diamond_repeat;
        else {
            seen.direct.append(of);
            if (SeenBases::has(seen.virtual_, of))
                flags |= vmi_non_diamond_repeat;
        }
    }
    const sema::Class described = analysis.class_of(of);
    for (sema::Base base_index : described.bases())
        flags |= vmi_flags(analysis, base_index, seen);
    return flags;
}
} // namespace

void plan_typeinfo(TypeIndex t, bool runtime, bool internal, bool elsewhere,
                   TypeinfoPlan &out)
{
    const SemanticAnalysis &analysis = sema::current_analysis();
    using Entry = TypeinfoPlan::Entry;
    using Storage = TypeinfoPlan::Storage;
    const Type &r = analysis.type_table[t];
    /* a plan reused for another type starts from nothing: no refusal, storage
       or entries of the last */
    out.refused = false;
    out.refusal = "";
    out.storage = Storage::Weak;
    out.entries.clear();
    out.library = "__class_type_info";
    out.length = 2;
    out.define = true;
    EntityIndex k;
    Optional<const DynamicClass &> d;
    switch (r.kind) {
    case Type::Kind::Fundamental:
        out.library = "__fundamental_type_info";
        break;
    case Type::Kind::ClassType: {
        k = r.entity;
        if (!analysis.entity_table[k].details().size) {
            /* [impl.clang] an incomplete class has no definition any
               translation unit could share: its object is internal, with
               its name, as a pointer to it */
            out.storage = Storage::Internal;
            break;
        }
        d = analysis.dynamic_of(analysis.class_of(k));
        const Entity &x = analysis.entity_table[k];
        if (x.details().base_count) {
            /* [impl.clang]: one public non-virtual base, dynamic as
               the class is unless it is empty */
            bool single = x.details().base_count == 1;
            if (single) {
                const Entity &b =
                    analysis.entity_table
                        [analysis.class_bases[x.details().first_base]];
                EntityIndex be =
                    analysis.type_table[b.type.unqualified()].entity;
                bool base_dynamic = static_cast<bool>(
                    analysis.dynamic_of(analysis.class_of(be)));
                bool is_dynamic = static_cast<bool>(d);
                single = !b.virtual_base && b.access == Access::Public &&
                         (analysis.empty_class(analysis.class_of(be)) ||
                          base_dynamic == is_dynamic);
            }
            if (single) {
                out.library = "__si_class_type_info";
                out.length = 3;
            } else {
                out.library = "__vmi_class_type_info";
                out.length = 3 + 2 * x.details().base_count;
            }
        }
        break;
    }
    case Type::Kind::Enumeration:
        out.library = "__enum_type_info";
        break;
    case Type::Kind::Function:
        out.library = "__function_type_info";
        break;
    case Type::Kind::Array:
        out.library = "__array_type_info";
        break;
    case Type::Kind::Pointer:
        out.library = "__pointer_type_info";
        out.length = 4;
        break;
    case Type::Kind::PointerToMember:
        out.library = "__pointer_to_member_type_info";
        out.length = 5;
        break;
    default:
        out.refused = true;
        out.refusal = "the std::type_info object of this kind of type";
        return;
    }
    if (runtime) {
        out.storage = Storage::Declared;
        out.define = false;
    } else if (internal) {
        out.storage = Storage::Internal;
    } else if (d && elsewhere) {
        out.storage = Storage::Declared;
        out.define = false;
    } else if (d && d->key_function &&
               !analysis.entity_table[d->key_function].inline_ &&
               (!analysis.entity_table[r.entity].instantiation ||
                analysis.is_explicit_specialization(
                    analysis.class_of(r.entity)))) {
        out.storage = Storage::Strong;
        if (!analysis.entity_table[d->key_function].defined) {
            out.storage = Storage::Declared;
            out.define = false;
        }
    } else {
        out.storage = Storage::Weak;
    }
    if (!out.define)
        return;
    out.entries.clear();
    for (uint32_t i = 2; i < out.length; i++)
        out.entries.append({});
    auto integer = [&](uint32_t index, uint64_t value) {
        out.entries[index - 2] = {.kind = Entry::Kind::Integer,
                                  .integer = value};
    };
    auto pointee = [&](uint32_t index, TypeIndex p) {
        out.entries[index - 2] = {.kind = Entry::Kind::Pointee, .type = p};
    };
    switch (r.kind) {
    case Type::Kind::Pointer:
    case Type::Kind::PointerToMember: {
        QualifiedType to = r.operand;
        const Type &pr = analysis.type_table[to.unqualified()];
        if (pr.kind == Type::Kind::Function && pr.non_throwing) {
            out.refused = true;
            out.refusal = "the std::type_info object of a pointer to a "
                          "noexcept function";
            return;
        }
        uint32_t qualifiers = 0;
        if (to.cv().has(cv_const))
            qualifiers |= pointer_const;
        if (to.cv().has(cv_volatile))
            qualifiers |= pointer_volatile;
        if (r.kind == Type::Kind::Pointer && pr.kind == Type::Kind::ClassType &&
            !analysis.entity_table[pr.entity].details().size)
            qualifiers |= pointer_incomplete;
        integer(2, qualifiers);
        pointee(3, to.unqualified());
        if (r.kind == Type::Kind::PointerToMember)
            pointee(4, analysis.entity_table[r.entity].type.unqualified());
        break;
    }
    case Type::Kind::ClassType: {
        const Entity &x = analysis.entity_table[k];
        if (out.length == 3 && x.details().base_count) {
            const Entity &b =
                analysis
                    .entity_table[analysis.class_bases[x.details().first_base]];
            pointee(2, b.type.unqualified());
        } else if (x.details().base_count) {
            SeenBases seen;
            uint32_t vmi = 0;
            const sema::Class derived = analysis.class_of(k);
            for (sema::Base base : derived.bases())
                vmi |= vmi_flags(analysis, base, seen);
            integer(
                2, vmi | (static_cast<uint64_t>(x.details().base_count) << 32));
            for (uint32_t i = 0; i < x.details().base_count; i++) {
                EntityIndex be =
                    analysis.class_bases[x.details().first_base + i];
                const Entity &b = analysis.entity_table[be];
                pointee(3 + 2 * i, b.type.unqualified());
                /* [abi:rtti-layout]: "__offset_flags: the low-order byte
                   are flags, the rest is the offset" ... a virtual base's
                   is its vbase offset's place in the virtual table
                   ([abi:vtable-components]), a negative number of bytes */
                auto offset = static_cast<int64_t>(b.details().offset);
                uint64_t bits = 0;
                if (b.access == Access::Public)
                    bits |= base_public;
                if (b.virtual_base) {
                    bits |= base_virtual;
                    offset = 0;
                    EntityIndex of =
                        analysis.type_table[b.type.unqualified()].entity;
                    offset = -8 * static_cast<int64_t>(
                                      VtableLayout{analysis}.vbase_offset_index(
                                          analysis.class_of(k),
                                          analysis.class_of(of)));
                }
                bits |= static_cast<uint64_t>(offset) << 8;
                integer(4 + 2 * i, bits);
            }
        }
        break;
    }
    default:
        break;
    }
}

} // namespace cplusplus
