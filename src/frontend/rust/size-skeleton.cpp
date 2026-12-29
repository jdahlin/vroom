/*
 * size-skeleton.cpp: whether two types have one size for whatever stands for
 * the parameters in them, which is what transmute asks for (core's
 * intrinsics::transmute; rustc has no more words for it than its E0512).
 *
 * A type's size is known when no parameter decides it.  Two whose size is not
 * are the same when they are one type, or when both are a pointer to things
 * that end in the same parameter or associated type: &T and *const T with
 * T: ?Sized, both one word or both two.
 */
module;

#include <utility>
#include <algorithm>
#include <stdint.h>

module rust;

import :internal;
import :check;

extern "C++" {

namespace rust
{

namespace
{

struct Skeleton {
    enum class Kind : uint8_t {
        None,  /* it depends on a parameter */
        Known, /* size */
        Pointer,
        Unsure, /* what is said of it here may not be so: anything goes */
    };
    Kind kind = Kind::None;
    bool is_never_null = false;
    uint32_t align = 1;
    uint64_t size = 0;
    Type *tail = nullptr; /* a pointer's: what it is to ends in it */
};

class Skeletons
{
  public:
    Skeletons(Program &of, bool allows_empty)
        : program(of), empty_has_size(allows_empty)
    {
    }
    Skeleton of(Type *t);

  private:
    Program &program;
    uint32_t depth = 0;
    /* [T; 0] is as large as every other [U; 0] */
    bool empty_has_size;

    Skeleton whole(Type *t);
    Skeleton of_array(Type *t);
    Skeleton of_adt(Type *t);
    /* a variant with nothing in it that has a size, or only a pointer: false
       if it has something else */
    bool only_pointer(Type *t, const Variant &v, Skeleton &pointer,
                      bool &is_unsure);
    bool has_known_size(Type *t);
};

/* ... of a t whose fields all have one */
Skeleton Skeletons::whole(Type *t)
{
    /* (a parameter's stand-in in it need not meet its bounds) */
    if (t->has_parameter)
        program.unit.quiet++;
    const Layout &layout = program.layout_of(t);
    if (t->has_parameter)
        program.unit.quiet--;
    return {.kind = Skeleton::Kind::Known,
            .align = layout.align,
            .size = layout.size};
}

/* (one too big for the target has no size) */
Skeleton Skeletons::of_array(Type *t)
{
    if (empty_has_size && !t->arguments[0]->has_parameter && !t->length)
        return {.kind = Skeleton::Kind::Known};
    Skeleton made = of(t->element);
    if (made.kind == Skeleton::Kind::Unsure)
        return made;
    if (made.kind != Skeleton::Kind::Known || t->arguments[0]->has_parameter ||
        (made.size && t->length >= largest_object / made.size))
        return {};
    made.size *= t->length;
    return made;
}

bool Skeletons::has_known_size(Type *t)
{
    return of(t).kind == Skeleton::Kind::Known;
}

bool Skeletons::only_pointer(Type *t, const Variant &v, Skeleton &pointer,
                             bool &is_unsure)
{
    for (uint32_t i = 0; i < v.fields.count; i++) {
        const Skeleton field = of(program.field_type(t, v, i));
        switch (field.kind) {
        case Skeleton::Kind::None:
            return false;
        case Skeleton::Kind::Unsure:
            is_unsure = true;
            break;
        case Skeleton::Kind::Known:
            if (field.size || field.align != 1)
                return false;
            break;
        case Skeleton::Kind::Pointer:
            if (pointer.kind == Skeleton::Kind::Pointer)
                return false;
            pointer = field;
            break;
        }
    }
    return true;
}

Skeleton Skeletons::of_adt(Type *t)
{
    const List<Variant> &variants = t->adt->variants;
    bool is_known = true;
    for (const Variant &v : variants)
        for (uint32_t i = 0; i < v.fields.count; i++)
            is_known = is_known && has_known_size(program.field_type(t, v, i));
    if (is_known)
        return whole(t);
    if (t->adt->is_union || variants.count > 2)
        return {};
    Skeleton first, second;
    bool is_unsure = false;
    if (!only_pointer(t, variants[0], first, is_unsure) ||
        (variants.count == 2 &&
         !only_pointer(t, variants[1], second, is_unsure)))
        return {};
    if (is_unsure)
        return {.kind = Skeleton::Kind::Unsure};
    if (variants.count == 1) {
        first.is_never_null =
            first.is_never_null || program.layout_of(t).niche.count() != 0;
        return first;
    }
    /* Option<&T> */
    if (first.kind != Skeleton::Kind::Pointer)
        std::swap(first, second);
    if (second.kind == Skeleton::Kind::Pointer || !first.is_never_null)
        return {};
    first.is_never_null = false;
    return first;
}

Skeleton Skeletons::of(Type *t)
{
    constexpr uint32_t deepest = 100;
    constexpr uint64_t pointer_size = 8;
    t = TypeTable::known(t);
    if (t->has_unknown || depth > deepest)
        return {.kind = Skeleton::Kind::Unsure};
    if (t->is(Type::Kind::Array))
        return of_array(t);
    if (!t->has_parameter)
        return whole(t);
    depth++;
    Skeleton made;
    switch (t->kind) {
    case Type::Kind::Reference:
    case Type::Kind::Pointer:
        if (Type *tail = program.unsized_tail(t->element);
            tail && tail->is(Type::Kind::Parameter) && !program.is_thin(tail))
            made = {.kind = Skeleton::Kind::Pointer,
                    .is_never_null = t->is(Type::Kind::Reference),
                    .tail = tail};
        else
            made = whole(t);
        break;
    case Type::Kind::Function:
        made = {.kind = Skeleton::Kind::Known,
                .align = pointer_size,
                .size = pointer_size};
        break;
    case Type::Kind::Definition:
        made = {.kind = Skeleton::Kind::Known};
        break;
    case Type::Kind::Tuple:
        made.kind = Skeleton::Kind::Known;
        for (Type *element : t->arguments)
            if (!has_known_size(element))
                made.kind = Skeleton::Kind::None;
        if (made.kind == Skeleton::Kind::Known)
            made = whole(t);
        break;
    case Type::Kind::Adt:
        made = of_adt(t);
        break;
    case Type::Kind::Closure:
    case Type::Kind::Opaque:
        made.kind = Skeleton::Kind::Unsure;
        break;
    default:
        break;
    }
    depth--;
    return made;
}

} // namespace

bool Program::may_transmute(Type *from, Type *to, const Module &in)
{
    from = types.resolve(from, false);
    to = types.resolve(to, false);
    if (from == to)
        return true;
    Skeletons skeletons(
        *this, unit.has_feature(*in.root(), "transmute_generic_consts"));
    const Skeleton a = skeletons.of(from), b = skeletons.of(to);
    if (has_infinite_type || a.kind == Skeleton::Kind::Unsure ||
        b.kind == Skeleton::Kind::Unsure)
        return true;
    if (a.kind != b.kind || a.kind == Skeleton::Kind::None)
        return false;
    return a.size == b.size && a.tail == b.tail;
}

} // namespace rust

} // extern "C++"
