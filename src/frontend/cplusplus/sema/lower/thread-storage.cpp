/*
 * thread-storage.cpp: [basic.stc.thread] variables with an object for each
 * thread, those that code initializes or destroys ([basic.start.dynamic]/7:
 * "deferred", here until the thread first names one).  The Itanium C++ ABI's
 * thread wrapper (_ZTW) and initialization function (_ZTH) of a variable
 * ([abi:mangling-special-ctor-dtor]).  Ported from emit/static-storage.cpp
 * and vir-build/synthesized.cpp.
 */
module;

#include <array>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

module cplusplus;

import :internal;
import :lower;
import :context;

extern "C++" {

namespace cplusplus::sema
{

using codegen::gen::Binary;
using codegen::gen::Compare;
using codegen::gen::FunctionBuilder;
using BlockLabel = codegen::gen::Label;
using codegen::gen::Scalar;
using codegen::gen::Value;

/* the address of `object`, this thread's if it has `linkage` for each */
Value Lowering::static_address(Symbol object, ObjectLinkage linkage,
                               FunctionBuilder &b) const
{
    if (is_per_thread(linkage))
        return back_end.thread_address(object, true, b);
    return b.symbol_address(object.reference());
}

void Lowering::call_each(const OwnedArray<Symbol> &functions,
                         FunctionBuilder &b)
{
    for (Symbol function : functions) {
        codegen::gen::Signature none;
        Value nothing;
        (void)b.call(b.symbol_address(function.reference()), none, &nothing, 0,
                     Scalar::I32, false);
    }
}

Optional<Lowering::ThreadVariable> Lowering::thread_variable(Variable v) const
{
    if (registry)
        hack_refused = true;
    for (const ThreadVariable &made : thread_variables)
        if (made.of == v)
            return made;
    return none_value;
}

/* `prefix`, _ZTH or _ZTW, and the variable's encoding */
static void thread_function_name(const char *prefix,
                                 const OwnedBuffer &variable, OwnedBuffer &made)
{
    common::buffer_string_append(made.get(), prefix);
    size_t skip = 0;
    if (variable.size() > 2 && !memcmp(variable.data(), "_Z", 2))
        skip = 2;
    if (!skip) {
        std::array<char, 16> length{};
        int n = snprintf(length.data(), length.size(), "%zu", variable.size());
        common::buffer_append(made.get(), length.data(),
                              static_cast<size_t>(n));
    }
    common::buffer_append(made.get(), variable.data() + skip,
                          variable.size() - skip);
}

/* the wrapper of `v`, whose object is made: one code initializes
   (`initialized`), one of another unit's, which may be, or ([impl.clang]) one
   of external linkage, which another unit names through its wrapper all the
   same; an inline variable's units each make their own.  False: refused */
bool Lowering::declare_thread_variable(Variable v, ObjectLinkage linkage,
                                       bool initialized)
{
    bool made_where_named = (v.is_inline() || v.is_constexpr()) &&
                            !v.specialization() && !v.instantiated_from();
    if (!initialized && (v.thread_storage() == ThreadStorage::Static ||
                         linkage == ObjectLinkage::InternalThread ||
                         made_where_named || !back_end.thread_runtime()))
        return true;
    if (context.microsoft_layout()) {
        thread_variables.append(
            {.of = v, .object = *symbols[v.index()], .initialized = true});
        return true;
    }
    if (!back_end.thread_runtime()) {
        context.not_yet(v.where(), "basic.stc.thread",
                        "lowering a thread_local variable that code may "
                        "initialize on this target");
        failed = true;
        return false;
    }
    /* [temp.explicit]/13: one another unit's explicit instantiation defines */
    bool defined =
        v.is_defined() && v.explicitly() != Explicitly::InstantiatedElsewhere;
    OwnedBuffer name;
    SymbolName(context, name.get()).symbol(v);
    bool internal = linkage == ObjectLinkage::InternalThread;
    ThreadVariable made{.of = v,
                        .object = *symbols[v.index()],
                        .wrapper = none_value,
                        .initializer = none_value,
                        .initialized = initialized,
                        .defined = defined};
    /* Apple's: the wrapper is the variable's one symbol, and does all */
    bool own_object = back_end.hides_thread_objects() &&
                      linkage == ObjectLinkage::ExternalThread;
    if (initialized && (defined || !own_object)) {
        OwnedBuffer function;
        thread_function_name("_ZTH", name, function);
        if (!defined)
            made.initializer =
                back_end.weak_function(function.data(), function.size());
        else if (back_end.hides_thread_objects())
            made.initializer = back_end.defined_function(function.data(),
                                                         function.size(), true);
        else if (linkage == ObjectLinkage::InstantiatedThread)
            made.initializer = back_end.explicitly_instantiated_function(
                function.data(), function.size());
        else
            made.initializer = back_end.defined_function(
                function.data(), function.size(), internal);
        /* ([impl.clang]: weak, in no COMDAT group: what it calls is the
           unit's own) */
        if (defined && is_vague(linkage) && !back_end.hides_thread_objects())
            back_end.weak(*made.initializer);
    }
    OwnedBuffer function;
    thread_function_name("_ZTW", name, function);
    if (own_object && !defined) {
        made.wrapper =
            back_end.declared_function(function.data(), function.size());
    } else if (internal || own_object) {
        made.wrapper = back_end.defined_function(function.data(),
                                                 function.size(), internal);
    } else {
        made.wrapper = back_end.explicitly_instantiated_function(
            function.data(), function.size());
        back_end.visibility(*made.wrapper, "hidden");
    }
    codegen::gen::Signature wrapper;
    wrapper.result(Scalar::Ptr);
    back_end.signature_note(*made.wrapper, wrapper);
    if (made.initializer) {
        codegen::gen::Signature none;
        back_end.signature_note(*made.initializer, none);
    }
    back_end.thread_wrapper(*made.wrapper);
    thread_variables.append(made);
    return true;
}

/* the object `v` names, by its wrapper; none of one no code initializes,
   which is read directly */
Optional<Value> Lowering::thread_object(Variable v, FunctionBuilder &b)
{
    if (!variable_symbol(v))
        return none_value;
    auto made = thread_variable(v);
    if (!made || !made->initialized)
        return none_value;
    if (!made->wrapper) {
        initialize_thread_on_demand(b);
        Value at = back_end.thread_address(made->object, v.is_defined(), b);
        if (!v.type().as_reference())
            return at;
        return b.load({.address = at,
                       .scalar = Scalar::Ptr,
                       .align = codegen::gen::scalar_size(Scalar::Ptr)});
    }
    codegen::gen::Signature signature;
    signature.result(Scalar::Ptr);
    Value nothing;
    Value wrapper = b.symbol_address(made->wrapper->reference());
    /* (the initialization may exit by an exception) */
    before_call(true, b);
    Value at = b.call(wrapper, signature, &nothing, 0, Scalar::Ptr, true);
    b.unwind_to({});
    return at;
}

/* a wrapper's function: the initialization, if there is one (another
   unit's variable's: if that unit has one), then the object's address, or
   what a reference refers to */
void Lowering::thread_wrapper(ThreadVariable variable)
{
    if (!variable.wrapper || (!variable.defined && !variable.initializer))
        return;
    codegen::gen::Signature signature;
    signature.result(Scalar::Ptr);
    vir::Function built{};
    begin_function(*variable.wrapper, false);
    FunctionBuilder b = body_builder(built, signature);
    if (variable.initializer) {
        Value function = b.symbol_address(variable.initializer->reference());
        BlockLabel there = b.label();
        BlockLabel done_ = b.label();
        if (!variable.defined) {
            b.branch_if(b.compare(Compare::Ne, function,
                                  b.integer(vir::Type::Ptr, 0), false),
                        there, done_);
            b.place(there);
        }
        codegen::gen::Signature none;
        Value nothing;
        (void)b.call(function, none, &nothing, 0, Scalar::I32, false);
        if (!variable.defined) {
            b.branch(done_);
            b.place(done_);
        }
    }
    Value at = back_end.thread_address(variable.object, variable.defined, b);
    if (variable.of.type().as_reference())
        at = b.load({.address = at,
                     .scalar = Scalar::Ptr,
                     .align = codegen::gen::scalar_size(Scalar::Ptr)});
    b.return_value(b.to_piece(at, Scalar::Ptr));
    (void)finish_void_body(variable.of.where(), built, b);
}

/* the initialization functions: an inline variable's or a specialization's
   its own, which has a guard; the others' run __tls_init, which initializes
   all of them the first time, in the order of their definitions */
void Lowering::thread_initialization()
{
    OwnedArray<Symbol> ordered;
    for (const DynamicInitializer &d : dynamic_initializers)
        if (d.function && d.thread && !d.guarded)
            ordered.append(*d.function);
    Optional<Symbol> all;
    if (!ordered.empty())
        all = back_end.defined_function("__tls_init", 10, true);
    for (const ThreadVariable &variable : thread_variables) {
        if (!variable.defined || !variable.initializer)
            continue;
        OwnedArray<Symbol> own;
        for (const DynamicInitializer &d : dynamic_initializers) {
            if (!(d.of == variable.of) || !d.function)
                continue;
            if (d.guarded)
                own.append(*d.function);
            else
                own.append(*all);
        }
        vir::Function built{};
        codegen::gen::Signature none;
        begin_function(*variable.initializer, false);
        FunctionBuilder b = body_builder(built, none);
        call_each(own, b);
        (void)finish_void_body(variable.of.where(), built, b);
    }
    if (!all)
        return;
    Symbol guard = back_end.object("__tls_guard", 11, 1, 1, false,
                                   ObjectLinkage::InternalThread);
    vir::Function built{};
    codegen::gen::Signature none;
    begin_function(*all, false);
    FunctionBuilder b = body_builder(built, none);
    const codegen::gen::Place first = {
        .address = back_end.thread_address(guard, true, b),
        .scalar = Scalar::U8,
        .align = 1};
    BlockLabel mine = b.label();
    BlockLabel done_ = b.label();
    b.branch_if(b.load(first), done_, mine);
    b.place(mine);
    b.store(first, b.integer(vir::Type::I32, 1));
    call_each(ordered, b);
    b.branch(done_);
    b.place(done_);
    (void)finish_void_body(dynamic_initializers[0].of.where(), built, b);
}

/* [stmt.dcl]/3 of a thread's object: no other thread initializes it, so its
   guard is one of the thread's, set once the object is made: "If the
   initialization exits by throwing an exception, the initialization is not
   complete, so it will be tried again" */
void Lowering::thread_static_local(const StaticLocal &local,
                                   const OwnedBuffer &name,
                                   ObjectLinkage linkage, FunctionBuilder &b)
{
    codegen::gen::Place first = {
        .address = back_end.thread_address(local.guard, true, b),
        .scalar = Scalar::U8,
        .align = 8};
    BlockLabel unmade = b.label();
    BlockLabel done_ = b.label();
    Value bit = b.integer(vir::Type::I32, local.bit);
    bool microsoft = context.microsoft_layout();
    if (microsoft) {
        /* (with those of the function's other variables) */
        first.scalar = Scalar::I32;
        first.align = 4;
        b.branch_if(b.binary(Binary::And, b.load(first), bit, false, false),
                    done_, unmade);
    } else {
        b.branch_if(b.load(first), done_, unmade);
    }
    b.place(unmade);
    {
        Restore<Optional<const OwnedBuffer &>> named(naming);
        Restore<uint32_t> counted(naming_count, 0);
        Restore<ObjectLinkage> linked(naming_linkage, linkage);
        naming = name;
        initialize_static(local.of, *symbols[local.of.index()],
                          local.initialize, b);
    }
    if (microsoft)
        bit = b.binary(Binary::Or, b.load(first), bit, false, false);
    b.store(first, bit);
    b.branch(done_);
    b.place(done_);
}

} // namespace cplusplus::sema

} // extern "C++"
