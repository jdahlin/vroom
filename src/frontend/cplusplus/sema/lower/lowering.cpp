/*
 * lowering.cpp: sema's model to VIR and the back end's symbols.
 */
module;

#include "common/hack-phase.h"
#include <algorithm>
#include <atomic>
#include <array>
#include <bit>
#include <ranges>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <string_view>
#include <utility>
#include "common/fail.h"
#include "port/task.h"
#include "port/sync.h"
#include <time.h>

#include <unistd.h>
module cplusplus;

import :internal;
import :model;
import :lower;
import :context;

extern "C++" {
extern int hack_child;

namespace cplusplus::sema
{

using codegen::gen::FunctionBuilder;
using codegen::gen::Passing;
using codegen::gen::Scalar;
using codegen::gen::Value;

/* [basic.types]: the scalar an object of `type` is held in: an integral
   type's by its width and signedness ([basic.fundamental]), a pointer,
   and a reference (its object's address, [abi:calls]); none for another
   type, not lowered yet */
Optional<Scalar> Lowering::scalar_of(Type type) const
{
    /* [ext:clang_atomic]: an atomic value is its T's */
    type = type.atomic_value();
    if (type.is_narrow_pointer())
        return none_value;
    /* [basic.fundamental]/14: std::nullptr_t has a pointer's size */
    if (type.as_pointer() || type.as_reference() || type.as_block_pointer() ||
        type.fundamental_type() == FundamentalType::StdNullptrT)
        return Scalar::Ptr;
    if (type.is_externref())
        return Scalar::Externref;
    /* [abi:member-pointers]: a pointer to data member is a ptrdiff_t (one
       to a member function is no scalar: held_in_memory()), an int in the
       Microsoft ABI */
    if (auto pointer = type.as_member_pointer()) {
        /* (Microsoft's of a class with virtual bases, two ints, has no
           layout yet) */
        if (pointer->to_function() || !context.layout(type))
            return none_value;
        return data_member_scalar();
    }
    /* [basic.fundamental]/12: float and double are IEEE-754's binary32 and
       binary64 on the targets, and long double on some */
    if (type.is_floating_point()) {
        FundamentalType which = type.representation();
        if (which == FundamentalType::Float)
            return Scalar::F32;
        if (which == FundamentalType::Double ||
            (which == FundamentalType::LongDouble &&
             context.float_format(which) == common::FloatFormat::Binary64))
            return Scalar::F64;
        return none_value;
    }
    /* [basic.fundamental]/10: an enumeration's values are its underlying
       type's, which its representation() is */
    if (!type.is_integral() && !type.is_enumeration())
        return none_value;
    FundamentalType which = type.representation();
    if (which == FundamentalType::Bool)
        return Scalar::Bool;
    bool is_signed = context.is_signed(which);
    uint32_t bits = context.width(which);
    /* [ext:clang_bit_int]: held in the next integer of a machine's width */
    if (is_bit_int(which) && bits <= 64)
        bits = std::bit_ceil(std::max(bits, 8U));
    switch (bits) {
    case 8:
        if (is_signed)
            return Scalar::I8;
        return Scalar::U8;
    case 16:
        if (is_signed)
            return Scalar::I16;
        return Scalar::U16;
    case 32:
        if (is_signed)
            return Scalar::I32;
        return Scalar::U32;
    case 64:
        if (is_signed)
            return Scalar::I64;
        return Scalar::U64;
    default:
        /* (__int128 and a wider _BitInt: two registers, wide.cpp) */
        return none_value;
    }
}

/* a constant of the model (a float's or a double's: the bits of a double)
   in a register of the scalar's type */
Value constant_value(Scalar scalar, int64_t value, FunctionBuilder &b)
{
    vir::Type type = codegen::gen::scalar_type(scalar);
    if (scalar == Scalar::Externref)
        return codegen::gen::WasmLaneOperations(b).null_reference();
    if (codegen::gen::scalar_is_float(scalar))
        return b.floating(type, std::bit_cast<double>(value));
    return b.integer(type, value);
}

/* [ext:gnu_attributes] used, constructor, destructor: emitted though nothing
   refers to it (asked_of: a specialization has its template's too, as
   clang's) */
static bool is_kept(const SymbolAttributes &asked)
{
    return asked.used || asked.before_main || asked.after_main;
}

/* [dcl.constexpr]/1: a constexpr function is inline, its definition emitted
   where it is used ([dcl.inline]/6) */
/* ... and so is a function of this translation unit alone
   ([basic.def.odr]/10: none is required of one not odr-used) */
static bool defined_where_used(Function f)
{
    if (hack_split(f.index().hashed()))
        return false;
    return f.is_inline() || f.constexpr_kind() != ConstexprKind::None ||
           has_local_symbol(f);
}

/* [impl.clang]: whether anything a destructor of `of` with this body runs
   could look at the virtual table pointers: not of a final class (they are
   its own already), nor with an empty body and members whose destructors
   are trivial */
static bool calls_virtual_functions(Class of, Statement body)
{
    if (of.is_final())
        return false;
    bool runs = body.kind() != StatementKind::Compound;
    if (!runs)
        for (Statement inner : body.statements())
            runs = runs || inner.kind() != StatementKind::Expression ||
                   inner.operand();
    for (Declaration d : of.members())
        if (auto member = d.as_data_member()) {
            auto inner = member->type().element_type().as_class();
            runs = runs || (inner && inner->has_nontrivial_destructor());
        }
    return runs;
}

/* [ext:gnu_attributes] gnu_inline ([impl.clang], of C++): the definition is
   for inlining alone, the function another unit's (one of internal linkage is
   this unit's all the same) */
static bool inlined_alone(Function f)
{
    return f.symbol_attributes().gnu_inline && !f.has_internal_linkage();
}

/* [temp.explicit]/14: the definition of an explicit instantiation declaration's
   function is another unit's, that of an inline one here for inlining alone
   ([impl.clang]; an always_inline one is made here) */
bool Lowering::inlined_from_elsewhere(Function f) const
{
    if (f.explicitly() != Explicitly::InstantiatedElsewhere || !f.body() ||
        back_end.is_unoptimized() || context.is_imported(f))
        return false;
    SymbolAttributes asked = asked_of(f);
    return !asked.always_inline && !asked.asks(SymbolRequest::Noinline) &&
           (f.is_declared_inline() ||
            f.constexpr_kind() != ConstexprKind::None);
}

/* ... and an implicit instantiation likewise ([abi:vague]) */
bool Lowering::made_where_used(Function f)

{
    bool instantiated = f.explicitly() == Explicitly::No &&
                        (f.specialization() || f.instantiated_from());
    return defined_where_used(f) || instantiated;
}

extern constinit thread_local uint32_t hack_job;
void hack_bodies_drop(uint32_t job);
static double hack_now()
{
    timespec t{};
    clock_gettime(CLOCK_MONOTONIC, &t);
    return static_cast<double>(t.tv_sec) * 1e3 + static_cast<double>(t.tv_nsec) * 1e-6;
}
extern double hack_waited[hack_most];
void Lowering::hack_round(uint32_t &next, Lowering **workers)
{
    struct Round {
        Lowering &main;
        std::atomic<uint32_t> next;
        Lowering **workers;
        OwnedArray<uint32_t> again;
        std::atomic<uint32_t> active = 0;
        double busy[hack_most] = {};
    } round{*this, next, workers, {}, 0, {}};
    if (port::task_budget() < hack_width)
        port::task_budget_set(hack_width);
    const uint32_t first = next;
    hack_ready = inline_used.size();
    const double start = hack_now();
    port::task_parallel_for(static_cast<size_t>(hack_width), hack_width, [](void *arg, size_t i) {
        Round &r = *static_cast<Round *>(arg);
        hack_me = static_cast<int>(i) + 1;
        if (!r.workers[i]) {
            r.workers[i] = new (common::OwnedPlacement{}, CountedHeap::allocate_zeroed(sizeof(Lowering))) Lowering(r.main.context, r.main.back_end);
            r.workers[i]->registry = &r.main;
            r.workers[i]->symbols.resize_zeroed(r.main.context.next_declaration());
        }
        Lowering &mine = *r.workers[i];
        for (;;) {
            /* (who is at work first: it may append until it is done) */
            const uint32_t working = r.active.load();
            uint32_t at = r.next.load();
            if (at >= std::atomic_ref(r.main.hack_ready).load(std::memory_order_acquire)) {
                if (!working)
                    break;
                port::thread_yield();
                continue;
            }
            r.active++;
            if (!r.next.compare_exchange_strong(at, at + 1)) {
                r.active--;
                continue;
            }
            hack_job = at;
            Function f = r.main.inline_used[at];
            const double from = hack_now();
            hack_refused = false;
            mine.function(f);
            r.busy[i] += hack_now() - from;
            if (hack_refused) {
                hack_bodies_drop(hack_job);
                HackLock hack;
                r.again.append(hack_job);
            }
            r.active--;
        }
        hack_me = 0;
    }, &round, 0);
    next = round.next.load();
    const double met = hack_now();
    back_end.hack_merge();
    std::ranges::sort(round.again.data(), round.again.data() + round.again.size());
    const double merged = hack_now();
    for (uint32_t job : round.again) {
        Function f = inline_used[job];
        function(f);
    }
    if (getenv("HACK_ROUNDS")) {
        fprintf(stderr, "round %u jobs, %u again: threads %.1f merge %.1f again %.1f ms; busy(waited)", next - first, round.again.size(), met - start, merged - met, hack_now() - merged);
        for (int i = 0; i < hack_width; i++)
            fprintf(stderr, " %.0f(%.0f)", round.busy[i], hack_waited[i + 1]);
        fprintf(stderr, "\n");
    }
}

static HackPhase h_lowering{"sema-lowering"};
void Lowering::translation_unit(const char *main_path)
{
    HackIn hack_in{h_lowering};
    context.main_path = main_path;
    if (hack_width > 0) {
        hack_number_closures(context);
        context.hack_reserve();
    }
    /* (the analysis is done: every declaration is made) */
    symbols.resize_zeroed(context.next_declaration());
    /* HACK: from here on several processes, each with its share of the functions */
    if (hack_lowerers > 1 && !hack_forked) {
        hack_number_closures(context);
        int me = 0;
        for (int j = 1; j < hack_lowerers && !me; j++)
            if (fork() == 0)
                me = j;
        hack_child = me;
        hack_part = me;
        hack_parts = hack_lowerers;
        const uint32_t end = context.next_declaration().hashed();
        uint32_t turn = 0;
        const auto ours = [&] { return static_cast<int>(turn++ % static_cast<uint32_t>(hack_lowerers)) == me; };
        for (uint32_t i = 1; i < end; i++)
            if (hack_split(i))
                hack_mark(i, !ours());
        for (const Context::UsedInstantiation &used : context.used_instantiations) {
            Declaration d = context.declaration(used.function);
            auto f = d.as_function();
            if (!f || !f->body() || f->explicitly() != Explicitly::No || f->is_deleted() || f->is_templated() || hack_split(d.index().hashed()) ||
                f->constexpr_kind() == ConstexprKind::Consteval || !(f->specialization() || f->instantiated_from()) || inlined_alone(*f) ||
                asked_of(*f).always_inline || ((f->is_constructor() || f->name().is_destructor()) && f->object_class()->has_virtual_bases()))
                continue;
            const bool mine = ours();
            hack_mark(d.index().hashed(), !mine);
            if (mine)
                context.hack_forced.append(d.index());
        }
    }
    /* [temp.explicit]/2: an explicit instantiation definition's
       specializations, used or not (first: a use finds the symbol) */
    for (uint32_t i = 0; i < context.explicit_instantiation_count(); i++)
        if (auto f = context.explicit_instantiation(i).as_function();
            f && !context.is_other_units(*f) &&
            f->constexpr_kind() != ConstexprKind::Consteval &&
            !f->is_templated()) {
            /* ([temp.expl.spec]/14, [dcl.inline]/6: an explicit
               specialization declared inline is defined where it is used,
               as any inline function) */
            if (f->explicitly() == Explicitly::Specialized &&
                defined_where_used(*f) && !is_kept(asked_of(*f)))
                continue;
            explicit_instantiation(*f);
        }
    if (context.has_alias)
        aliases(context.global_scope());
    /* [dcl.asm] */
    for (const Context::FileAssembly &assembly :
         context.assemblies_in_unit_order()) {
        OwnedBuffer characters;
        context.characters(assembly.text, characters.get());
        back_end.file_assembly({characters.data(), characters.size()});
    }
    scope(context.global_scope());
    for (DeclarationIndex d : context.hack_forced)
        if (auto f = context.declaration(d).as_function(); f && f->body())
            (void)function_symbol(*f);
    explicit_specializations();
    kept_instantiations();
    /* (a function lowered may use another inline one: the list grows as
       it is walked) */
    uint32_t next = 0;
    uint32_t next_implicit = 0;
    uint32_t next_destructor = 0;
    uint32_t next_constructor = 0;
    uint32_t next_thunk = 0;
    uint32_t next_destroyer = 0;
    uint32_t next_closure = 0;
    uint32_t next_initializer = 0;
    uint32_t next_thread = 0;
    uint32_t next_local = 0;
    const char *const fewest = getenv("HACK_MIN");
    const uint32_t hack_fewest = fewest ? static_cast<uint32_t>(atoi(fewest)) : 32;
    Lowering *workers[hack_most] = {};
    hack_threaded = hack_width > 1;
    if (hack_width > 0)
        back_end.hack_begin();
    if (hack_threaded) {
        inline_used.reserve(inline_used.size() + (1u << 20));
        published.resize_zeroed(context.next_declaration().hashed() + 1);
        for (uint32_t i = 1; (i = context.hack_skip(i)) < context.next_declaration().hashed(); i++)
            if (auto made = symbols[DeclarationIndex::numbered(i)])
                published[i] = made->reference() + 1;
    }
    /* (each a copy: a body may append to its list) */
    for (;;) {
        if (hack_threaded && inline_used.size() - next > hack_fewest) {
            hack_round(next, workers);
            continue;
        }
        if (next < inline_used.size()) {
            function(inline_used[next++]);
        } else if (next_destructor < destructor_bodies.size()) {
            DestructorBody body = destructor_bodies[next_destructor++];
            destructor_body(body);
        } else if (next_constructor < complete_structors.size()) {
            CompleteStructor made = complete_structors[next_constructor++];
            if (made.emitted)
                function(made.function, made.symbol);
        } else if (next_thunk < thunks.size()) {
            ThunkBody body = thunks[next_thunk++];
            if (body.emitted)
                thunk_body(body);
        } else if (next_destroyer < array_destroyers.size()) {
            ArrayDestroyer destroyer = array_destroyers[next_destroyer++];
            array_destroyer(destroyer);
        } else if (next_closure < copy_closures.size()) {
            CopyClosure closure = copy_closures[next_closure++];
            copy_closure(closure);
        } else if (terminating && !terminating_defined) {
            terminating_body();
        } else if (noop && !noop_defined) {
            noop_coroutine_body();
        } else if (next_implicit < implicit_members.size()) {
            ImplicitMember member = implicit_members[next_implicit++];
            implicit_member_body(member);
        } else if (next_thread < thread_variables.size()) {
            thread_wrapper(thread_variables[next_thread++]);
        } else if (next_initializer < dynamic_initializers.size()) {
            /* (an initializer may be the first use of a function, and that
               of another variable initialized dynamically) */
            if (hack_width > 0)
                std::sort(dynamic_initializers.begin() + next_initializer, dynamic_initializers.end(),
                          [&](const DynamicInitializer &x, const DynamicInitializer &y) {
                              if (x.lowered != y.lowered)
                                  return x.lowered;
                              if (context.precedes(x.of.definition_where(), y.of.definition_where()))
                                  return true;
                              if (context.precedes(y.of.definition_where(), x.of.definition_where()))
                                  return false;
                              return back_end.hack_name(x.object) < back_end.hack_name(y.object);
                          });
            if (!dynamic_initializers[next_initializer].lowered)
                dynamic_initializer(next_initializer);
            next_initializer++;
        } else if (next_local < named_locals.size()) {
            define_enclosing(named_locals[next_local++]);
        } else {
            break;
        }
    }
    hack_threaded = false;
    dynamic_initialization(main_path);
    thread_initialization();
    every_named_local_defined();
    if (hack_width > 0)
        back_end.hack_order();
#ifdef HACK_TIMED
    unsigned long long used = 0, unused = 0, n = 0, u = 0;
    for (uint32_t i = 1; i < context.next_declaration().hashed() && i < (1u << 22); i++) {
        if (!hack_body_time[i])
            continue;
        const DeclarationIndex at = DeclarationIndex::numbered(i);
        if (symbols[at]) { used += hack_body_time[i]; n++; }
        else {
            unused += hack_body_time[i]; u++;
            size_t k = 1; const char *y = "?";
            Declaration d = context.declaration(at);
            if (!(d.name() == Name{0})) y = context.spelling(d.name(), &k);
            fprintf(stderr, "UNUSED %u %.*s\n", hack_body_time[i], static_cast<int>(k), y);
        }
    }
    fprintf(stderr, "PHASE bodies-lowered %llu %llu\nPHASE bodies-never-lowered %llu %llu\n", used * 100, n, unused * 100, u);
#endif
}

/* the implicit instantiations that are emitted though nothing here uses them:
   [ext:gnu_attributes] the functions with the attribute used, and ... */
void Lowering::kept_instantiations()
{
    for (uint32_t i = 0; i < context.used_instantiations.size(); i++) {
        auto f = context.declaration(context.used_instantiations[i].function)
                     .as_function();
        if (!f || !f->body() || !asked_of(*f).used ||
            f->explicitly() != Explicitly::No || f->is_templated())
            continue;
        /* (whether a header the unit includes made it is not known: its
           place may be in the template that a header it does not include
           instantiated) */
        if (i < context.leading_used && context.watch()) {
            (*context.watch()).order_unknown(f->where().token_number());
            if (context.is_beyond_unit(f->where()))
                continue;
        }
        function_symbol(*f);
    }
    /* [impl.clang]: a template's variable that is used and whose
       initialization or destruction does something, though only code that is
       not emitted names it */
    for (uint32_t i = 0; i < context.used_variables.size(); i++) {
        auto v = context.declaration(context.used_variables[i]).as_variable();
        if (!v || !v->is_defined() || symbols[v->index()] ||
            v->explicitly() != Explicitly::No || v->is_pattern() ||
            v->is_thread_local() || context.is_imported(*v) ||
            !initialized_with_effects(*v))
            continue;
        /* (nor is it known which header used it) */
        if (i < context.leading_used_variables && context.watch()) {
            (*context.watch()).order_unknown(v->where().token_number());
            if (context.is_beyond_unit(v->where()))
                continue;
        }
        (void)variable_symbol(*v);
    }
}

/* the explicit specializations and instantiations of variables and the
   members of the explicitly specialized classes, which are in no scope; the
   virtual tables of the explicitly instantiated ones, which the units with
   an explicit instantiation declaration leave to this one
   ([temp.explicit]/11) */
void Lowering::explicit_specializations()
{
    for (uint32_t i = 0; i < context.explicit_instantiation_count(); i++) {
        if (auto c = context.explicit_instantiation(i).as_class();
            c && !context.is_other_units(*c)) {
            if (c->explicitly() == Explicitly::Specialized)
                scope(c->members());
            else if (c->is_dynamic())
                define_tables(*c);
        }
    }
    explicit_variables(none_value);
}

/* the explicitly instantiated variables of the definitions before `at`,
   which are initialized before the variable there */
void Lowering::explicit_variables(Optional<Location> at)
{
    for (; next_explicit < context.explicit_instantiation_count();
         next_explicit++) {
        auto v = context.explicit_instantiation(next_explicit).as_variable();
        if (!v || !v->is_defined() || symbols[v->index()] ||
            context.is_other_units(*v))
            continue;
        if (v->explicitly() == Explicitly::Specialized &&
            object_linkage(*v) == ObjectLinkage::Vague && !asked_of(*v).used)
            continue;
        if (at && !context.precedes(v->definition_where(), *at))
            return;
        variable(*v);
        initialize_dynamically(*v);
    }
}

/* [class.default.ctor]/4: "A default constructor that is defaulted and
   not defined as deleted is implicitly defined when it is odr-used";
   [class.dtor]/10: "A destructor that is defaulted and not defined as
   deleted is implicitly defined when it is odr-used"; each "an inline
   public member of its class" ([class.default.ctor]/1, [class.dtor]/2):
   weak, in each unit that uses it ([abi:vague]) */
Symbol Lowering::implicit_member(Class c, bool destructor, bool complete)
{
    if (registry) {
        HackLock hack;
        return registry->implicit_member(c, destructor, complete);
    }
    /* (Microsoft's ABI has one constructor for both) */
    if (!c.has_virtual_bases() || (context.microsoft_layout() && !destructor))
        complete = false;
    for (const ImplicitMember &made : implicit_members)
        if (made.of == c && made.destructor == destructor &&
            made.complete == complete)
            return made.symbol;
    StructorSymbol variant = StructorSymbol::Base;
    if (complete)
        variant = StructorSymbol::Complete;
    OwnedBuffer name;
    SymbolName mangler(context, name.get());
    mangler.implicit_member_symbol(c, destructor, variant);
    Symbol made = back_end.inline_function(name.data(), name.size(),
                                           unit_local(c, mangler));
    variant_attributes(made, none_value, c);
    /* ([ext:gnu_attributes]: the attribute of the one declared as defaulted) */
    Optional<Function> declared = c.default_constructor();
    if (destructor)
        declared = c.destructor();
    if (declared && asked_of(*declared).always_inline)
        back_end.always_inline(made);
    implicit_members.append({.of = c,
                             .destructor = destructor,
                             .complete = complete,
                             .symbol = made});
    return made;
}

Lowering::CallShape::Hidden Lowering::hidden_parameter(Class c, bool destructor,
                                                       bool complete) const
{
    using Hidden = CallShape::Hidden;
    if (!c.has_virtual_bases())
        return Hidden::None;
    if (context.microsoft_layout() && !destructor)
        return Hidden::MostDerived;
    if (context.microsoft_layout() || complete)
        return Hidden::None;
    return Hidden::Vtt;
}

Value Lowering::hidden_argument(CallShape::Hidden hidden,
                                const Optional<BaseSubobject> &base,
                                FunctionBuilder &b)
{
    if (hidden == CallShape::Hidden::Vtt)
        return b.to_piece(*base->vtt, Scalar::Ptr);
    if (base && base->most_derived)
        return b.to_piece(*base->most_derived, Scalar::I32);
    return b.to_piece(b.integer(vir::Type::I32, static_cast<int64_t>(!base)),
                      Scalar::I32);
}

void Lowering::take_hidden(CallShape::Hidden hidden, Value given,
                           FunctionBuilder &b)
{
    if (hidden == CallShape::Hidden::Vtt)
        vtt_value = given;
    else if (hidden == CallShape::Hidden::MostDerived)
        most_derived = b.from_piece(given, Scalar::I32);
}

void Lowering::implicit_member_body(const ImplicitMember &member)
{
    AbiSignature abi;
    auto hidden =
        hidden_parameter(member.of, member.destructor, member.complete);
    bool throws = default_construction_throws(member.of);
    if (member.destructor)
        throws = destruction_throws(member.of);
    begin_function(member.symbol, !throws);
    bool returns = structor_returns_object(member.destructor);
    abi_signature({.member = true, .returns_object = returns, .hidden = hidden},
                  abi);
    vir::Function built{};
    FunctionBuilder b = body_builder(built, abi.signature);
    OwnedArray<Value> incoming;
    incoming_pieces(abi, incoming, b);
    this_value = incoming[object_group];
    if (returns)
        returned_object = this_value;
    if (member.destructor && context.microsoft_layout() &&
        member.of.virtual_destructor_slot())
        this_value = b.offset(*this_value,
                              -given_past(member.of, member.of.destructor()));
    if (hidden != CallShape::Hidden::None)
        take_hidden(hidden, incoming[abi.hidden_group], b);
    instrument(member.symbol, b);
    /* [class.cdtor]/4: the destructor's own class's virtual functions */
    if (member.destructor) {
        store_vtable_pointers(member.of, *this_value, vtt_value, b);
        guard_subobjects(member.of, *this_value, b);
        destroy_subobjects(member.of, *this_value, b);
    } else {
        initialize_subobjects(member.of, *this_value, none_value,
                              member.complete, b);
        /* (the temporaries the default member initializers keep) */
        destroy_live(0, live.size(), b);
    }
    (void)finish_void_body(member.of.where(), built, b);
}

/* The one entry of each function made, before anything asks how a type is
   passed: its own symbol's instruction set, and none of the state of the one
   before. */
void Lowering::begin_function(Symbol symbol, bool terminates)
{
    building = symbol;
    block_bytes = 0;
    vectors = back_end.vector_registers(symbol);
    parameters_as_written = false;
    /* (what the last one placed: the table is as long as the unit) */
    for (DeclarationIndex placed : placed_locals)
        locals[placed] = none_value;
    placed_locals.resize(0);
    suspending = {};
    coroutine_parameters.resize(0);
    locals.resize_zeroed(context.next_declaration());
    lowered = none_value;
    body_block = none_value;
    this_value = none_value;
    lowered_through = none_value;
    returned_object = none_value;
    vtt_value = none_value;
    most_derived = none_value;
    returned = {};
    result_object = none_value;
    result_in_memory = false;
    elided.resize(0);
    sized_parameters.resize(0);
    variable_counts.resize(0);
    begin_unwinding(terminates);
    failed = false;
}

/* the builder of the function begun */
FunctionBuilder Lowering::body_builder(vir::Function &built,
                                       codegen::gen::Signature &signature)
{
    debug.begin(*building, !lowered || !asked_of(*lowered).no_debug.asked);
    return {&built,
            back_end.target(),
            (*building).reference(),
            signature,
            back_end.microsoft_convention(),
            back_end.signed_wraps()};
}

void Lowering::place_local(Declaration v, Value at)
{
    if (!locals[v.index()])
        placed_locals.append(v.index());
    locals[v.index()] = at;
}

void Lowering::return_nothing(FunctionBuilder &b)
{
    if (returned_object)
        b.return_scalar(*returned_object, Scalar::Ptr);
    else
        b.return_void();
}

void Lowering::return_class(const Passing &p, const Value *pieces,
                            FunctionBuilder &b)
{
    if (returned_object)
        return_nothing(b);
    else
        b.return_pieces(p, pieces);
}

bool Lowering::finish_void_body(Location at, vir::Function &built,
                                FunctionBuilder &b)
{
    if (failed)
        return false;
    if (!b.is_terminated())
        return_nothing(b);
    return finish_body(at, built, b);
}

bool Lowering::finish_body(Location at, vir::Function &built,
                           FunctionBuilder &b)
{
    if (!failed)
        finish_unwinding(at, b);
    if (failed)
        return false;
    if (!b.finish()) {
        context.not_yet(at, "implimits", "a function past a VIR limit");
        return false;
    }
    if (!back_end.is_unoptimized())
        b.mark_cold_blocks();
    codegen::gen::NamedBlocks named;
    b.take_named_blocks(named);
    named.unprotected =
        lowered && asked_of(*lowered).asks(SymbolRequest::NoStackProtector);
    debug.finish(named);
    if (back_end.warns_of_frames()) {
        /* (one the lowering made up is of no declaration: an initializer) */
        DiagnosticText name;
        Location defined = at;
        if (lowered) {
            context.format(name, "{}", Declaration(*lowered));
            /* (at is its first declaration) */
            if (auto body = lowered->body())
                defined = body->where();
        } else
            context.format(name, "a function made for the declaration");
        back_end.frame_site(*building, context.engine_location(defined),
                            name.text());
    }
    back_end.function_body(*building, built, named);
    /* (no other body is this symbol's) */
    building = none_value;
    return true;
}

/* a function of a namespace or a class */
void Lowering::namespace_function(Function f)
{
    /* (a specialization or a class template specialization's
       member: emitted where used, or as its explicit declaration
       says) */
    bool instantiated = f.specialization() || f.instantiated_from() ||
                        f.explicitly() != Explicitly::No;
    if (instantiated || inlined_alone(f))
        return;
    if (!defined_where_used(f)) {
        if (hack_foreign(f.index().hashed()) && f.body())
            number_closures(f);
        if (hack_foreign(f.index().hashed()) || context.is_other_units(f))
            return;
        number_closures(f);
        if (hack_width > 0 && (asked_of(f).before_main || asked_of(f).after_main))
            function_symbol(f); /* (numbered in the order they are written) */
        if (hack_width > 0)
            inline_used.append(f);
        else
            function(f);
        return;
    }
    if (f.body() && is_kept(asked_of(f)))
        function_symbol(f);
    /* [abi:vague-vtable]: a key function declared inline after its
       class: the virtual table is where it is defined, used or not */
    if (f.body() && f.is_inline_out_of_class())
        if (auto of = f.object_class();
            of && f.is_virtual() && key_function(*of) == f)
            define_tables(*of);
}

/* [class.friend]/6: the functions friend declarations of `c` alone define: no
   scope has them.  (Of a class attached to a named module they are not
   implicitly inline, /7) */
void Lowering::hidden_friends(Class c)
{
    for (Optional<FriendIndex> at = c.first_friend(); at;) {
        auto friend_ = c.next_friend(at);
        if (!friend_ || !friend_->is_hidden())
            continue;
        auto f = friend_->as_function();
        if (f && f->body() && !f->is_templated() &&
            friends_defined.insert(f->index()))
            namespace_function(*f);
    }
}

/* [impl.clang]: in the order of the declarations, which numbers the closure
   types without a function ($_0); a variable defined after a function that
   names it has its object at that use (variable_symbol()) */
void Lowering::scope(Scope region)
{
    for (Declaration d : context.in_unit_order(region)) {
        if (auto f = d.as_function()) {
            namespace_function(*f);
        } else if (auto v = d.as_variable()) {
            /* (an inline one of another module unit's: where it is used) */
            if (context.is_other_units(d))
                continue;
            explicit_variables(v->definition_where());
            variable(*v);
            initialize_dynamically(*v);
        } else if (auto n = d.as_namespace()) {
            scope(n->members());
        } else if (auto c = d.as_class()) {
            if (c->has_module_tables() && !context.is_other_units(d))
                define_tables(*c);
            scope(c->members());
            hidden_friends(*c);
        }
    }
}

/* [ext:gnu_attributes] alias("symbol") and ifunc("symbol"), of a namespace's functions and
   variables and the static data members; [impl.clang]: a block's or a member
   function's names a symbol of another unit */
void Lowering::aliases(Scope region)
{
    for (Declaration d : context.in_unit_order(region)) {
        if (auto n = d.as_namespace()) {
            aliases(n->members());
        } else if (auto c = d.as_class()) {
            if (!d.is_pattern())
                aliases(c->members());
        } else if (auto f = d.as_function()) {
            if (const SymbolAttributes &asked = f->symbol_attributes();
                asked.alias_of && !f->object_class() && !f->specialization())
                alias(d, asked);
        } else if (auto v = d.as_variable()) {
            if (const SymbolAttributes &asked = v->symbol_attributes();
                asked.alias_of && !v->is_pattern())
                alias(d, asked);
        }
    }
}

void Lowering::alias(Declaration entity, const SymbolAttributes &asked)
{
    size_t length = 0;
    const char *name = context.spelling(*asked.alias_of, &length);
    if (entity.is_defined()) {
        context.ill_formed(entity.where(), "ext:gnu_attributes",
                           asked.is_ifunc
                               ? "definition '{}' cannot also be an ifunc"
                               : "definition '{}' cannot also be an alias",
                           entity.name());
        failed = true;
        return;
    }
    auto of = definition_named(context.global_scope(), {name, length});
    for (uint32_t i = 0; !of && i < context.explicit_instantiation_count();
         i++) {
        Declaration d = context.explicit_instantiation(i);
        if (has_symbol(d, {name, length}))
            of = d;
    }
    if (asked.is_ifunc) {
        Optional<Function> resolver;
        if (of)
            resolver = of->as_function();
        if (!resolver || !resolver->body()) {
            context.ill_formed(entity.where(), "ext:gnu_attributes",
                               "ifunc must point to a defined function");
            failed = true;
            return;
        }
        if (!resolver->return_type().as_pointer()) {
            context.ill_formed(entity.where(), "ext:gnu_attributes",
                               "ifunc resolver function must return a "
                               "pointer");
            failed = true;
            return;
        }
    }
    if (!of) {
        context.ill_formed(entity.where(), "ext:gnu_attributes",
                           "alias must point to a defined variable or "
                           "function");
        failed = true;
        return;
    }
    if (auto function = of->as_function();
        function &&
        (function->is_constructor() || function->name().is_destructor())) {
        refuse(entity.where(), "ext:gnu_attributes",
               "an alias of a constructor or destructor");
        return;
    }
    // TODO: #1851 a static function cannot get an alias
    if (has_local_symbol(entity)) {
        refuse(entity.where(), "ext:gnu_attributes",
               "an alias with internal linkage");
        return;
    }
    /* (one emitted where it is used is used here) */
    if (auto kept = symbol_of(*of); kept && of->is_defined())
        back_end.keep(*kept);
    if (auto made = symbol_of(entity))
        back_end.alias(*made, name, length, asked.is_ifunc);
}

Optional<Symbol> Lowering::symbol_of(Declaration entity)
{
    if (auto function = entity.as_function())
        return function_symbol(*function);
    return variable_symbol(*entity.as_variable());
}

/* the function or variable of the symbol, defined here or an alias itself */
Optional<Declaration> Lowering::definition_named(Scope region,
                                                 std::string_view symbol)
{
    for (Declaration d : context.in_unit_order(region)) {
        Optional<Scope> inside;
        if (auto n = d.as_namespace())
            inside = n->members();
        else if (auto c = d.as_class(); c && !d.is_pattern())
            inside = c->members();
        if (inside) {
            if (auto found = definition_named(*inside, symbol))
                return found;
            continue;
        }
        if (has_symbol(d, symbol))
            return d;
    }
    return none_value;
}

bool Lowering::has_symbol(Declaration entity, std::string_view symbol)
{
    auto f = entity.as_function();
    if ((!f && !entity.as_variable()) || entity.is_pattern())
        return false;
    SymbolAttributes asked = asked_of(entity);
    bool defined = entity.is_defined();
    if (f)
        defined = f->body().has_value();
    if (!asked.alias_of && !defined)
        return false;
    size_t length = 0;
    if (asked.asm_label) {
        const char *given = context.spelling(*asked.asm_label, &length);
        return std::string_view(given, length) == symbol;
    }
    /* (a symbol has its entity's identifier in it) */
    if (entity.name().is_identifier()) {
        const char *own = context.spelling(entity.name(), &length);
        if (!symbol.contains(std::string_view(own, length)))
            return false;
    }
    OwnedBuffer name;
    SymbolName mangler(context, name.get());
    if (f && (f->is_constructor() || f->name().is_destructor())) {
        mangler.structor_symbol(*f, StructorSymbol::Complete);
        if (std::string_view(name.data(), name.size()) == symbol)
            return true;
        OwnedBuffer base;
        SymbolName(context, base.get())
            .structor_symbol(*f, StructorSymbol::Base);
        return std::string_view(base.data(), base.size()) == symbol;
    }
    mangler.symbol(entity);
    return std::string_view(name.data(), name.size()) == symbol;
}

/* the closures named early in `f` or before it (Context::named_early) */
void Lowering::number_closures(Function f)
{
    if (context.is_beyond_unit(f.where()))
        return;
    auto count = static_cast<uint32_t>(context.named_early.end() -
                                       context.named_early.begin());
    /* (Context::lowering_begins saw to those) */
    next_early = std::max(next_early, context.leading_early);
    for (; next_early < count; next_early++) {
        Context::NamedEarly early = context.named_early.begin()[next_early];
        Closure closure =
            *context.declaration(early.closure).as_class()->closure();
        Optional<Function> within;
        for (Optional<Closure> c = closure; c;) {
            within = none_value;
            if (auto in = c->context())
                within = in->as_function();
            c = none_value;
            if (within)
                if (auto of = within->object_class())
                    c = of->closure();
        }
        if (within != f && !context.precedes(early.at, f.where()))
            return;
        if (!Context::closure_numbered(closure))
            (void)context.unit_number(closure.type());
    }
}

/* [dcl.fct.def.general]: a defined function's symbol and body; a function
   only declared needs no symbol until a call names it */
void Lowering::function(Function f, Optional<Symbol> as,
                        Optional<Thunk> through)
{
    auto body = f.body();
    if (!body)
        return;
    if (context.body_waits(f))
        return; /* HACK: another part has it */
    /* [expr.const]/13: an immediate function is only evaluated, never
       emitted */
    if (f.constexpr_kind() == ConstexprKind::Consteval)
        return;
    context.uses(f);
    context.uses_definition(body->where());
    /* [dcl.fct]: a void result, a scalar's, or an object of class type
       ([abi:calls]); [class.this]/1: a member function's object pointer
       first.  The parameters are passed as the signature says when each is
       a scalar or an object of class type the target classifies; of
       another function, a body may not read one (refused there) */
    Type returns = f.return_type();
    ParameterList parameters = f.definition_parameters();
    /* [abi:mangling-special-ctor-dtor]: `as` is a complete object
       constructor's or destructor's symbol, f's own the base object one's */
    Optional<Class> of = f.object_class();
    bool complete = as && !through;
    bool structor = f.is_constructor() || f.name().is_destructor();
    bool member = of.has_value();
    CallShape shape{.returns = returns,
                    .member = member,
                    .returns_object = returns_object(f),
                    .variadic = parameters.variadic()};
    if (structor)
        shape.hidden =
            hidden_parameter(*of, f.name().is_destructor(), complete);
    shape.declare(parameters);
    /* (its instruction set says how a vector is passed) */
    Symbol symbol = as.value_or(function_symbol(f));
    /* [dcl.fct.def.coroutine]/5: the body is another function's, which
       this one calls */
    CoroutineLowering coroutine;
    if (f.is_coroutine() && !coroutine_body(f, coroutine))
        return;
    begin_function(symbol, non_throwing(f) && !filters_exceptions(f));
    allow_exceptions(f);
    if (f.is_coroutine())
        suspending = coroutine;
    lowered = f;
    lowered_through = through;
    parameters_as_written =
        !f.specialization() && f.instantiation() == Instantiation::NotBegun;
    if (asked_of(f).naked && !structor) {
        naked_function(f, *body);
        return;
    }
    /* (its callee would have to keep all of v8 to v23) */
    if (f.parameters().declared().convention ==
        CallingConvention::Arm64Vector) {
        refuse(f.where(), "ext:gnu_attributes",
               "lowering a function that has aarch64_vector_pcs");
        return;
    }
    AbiSignature abi;
    abi_signature(shape, abi);
    if (abi.described == Described::Nothing) {
        context.not_yet(f.where(), "abi:calls",
                        "lowering a function of this return type");
        return;
    }
    if (abi.described == Described::WithoutParameters &&
        !ignores_parameters(shape)) {
        context.not_yet(f.where(), "abi:calls",
                        "lowering a function of these parameter types");
        return;
    }
    const Passed &result = abi.result;
    vir::Function built{};
    FunctionBuilder b = body_builder(built, abi.signature);
    if (parameters.variadic())
        b.variadic();
    returned = result;
    /* (SPEC-vir.md 9.3: the sret pointer read first, with the parameters) */
    result_in_memory =
        result.aggregate && result.passing.kind == Passing::Kind::Result;
    if (result_in_memory && !abi.result_is_parameter)
        result_object = b.result_pointer();
    OwnedArray<Value> incoming;
    incoming_pieces(abi, incoming, b);
    if (abi.result_is_parameter) {
        result_object = incoming[abi.result_group];
        returned_object = result_object;
    }
    if (member)
        this_value = incoming[object_group];
    /* [abi:vcall.implementation]: a thunk that is a second copy of the body
       is entered with the base class subobject */
    if (through)
        this_value = adjusted(*this_value, through->this_constant,
                              through->this_entry, false, b);
    if (shape.returns_object)
        returned_object = this_value;
    if (shape.hidden != CallShape::Hidden::None)
        take_hidden(shape.hidden,
                    incoming[abi.groups[abi.hidden_group].first_piece], b);
    if (context.microsoft_layout() && f.is_virtual())
        this_value = b.offset(*this_value, -given_past(*of, f));
    if (member)
        debug.object_parameter(
            *of, context.type_of(f).as_function_type()->qualifiers().cv,
            *this_value, b);
    if (abi.described == Described::Whole) {
        parameter_slots(f, abi, incoming, b);
        parameter_bounds(f, b);
    }
    debug.define(f, body->where());
    body_block = *body;
    checks_bounds =
        back_end.checks_array_bounds() && !asked_of(f).unchecked_bounds;
    instrument(symbol, b);
    /* [class.base.init]/13: a constructor initializes the bases, then the
       members, before its compound-statement */
    bool function_try = body->kind() == StatementKind::Try && member;
    if (f.is_constructor() && !function_try)
        initialize_subobjects(*of, *this_value, f, complete, b);
    /* [class.cdtor]/4: "When a virtual function is called directly or
       indirectly from a constructor or from a destructor ... the function
       called is the final overrider in the constructor’s or destructor’s
       class" */
    if (f.name().is_destructor() && calls_virtual_functions(*of, *body))
        store_vtable_pointers(*of, *this_value, vtt_value, b);
    if (of && !as)
        key_function_tables(*of, f);
    /* (an object returned in registers that has a destructor: the variable
       returned is made where they are loaded from, not copied) */
    if (result.aggregate && !result_object && !trivially_destructible(returns))
        result_object = temporary(returns, b);
    if (result_object && context.elides_copies())
        find_elided_variables(*body);
    if (f.name().is_destructor() && !function_try)
        guard_subobjects(*of, *this_value, b);
    if (suspending.active)
        coroutine_start(b);
    else if (function_try)
        try_statement(*body, b, f, complete);
    else
        statement(*body, b);
    if (failed)
        return;
    /* [basic.start.main]/5: "If control flows off the end of the
       compound-statement of main, the effect is equivalent to a return with
       operand 0"; [stmt.return]/2: "Otherwise, flowing off the end of a
       function other than main or a coroutine results in undefined
       behavior": a trap there */
    if (!b.is_terminated()) {
        debug.place(context.closing_brace(body->where()), b);
        /* [stmt.return]/2: "Flowing off the end of a ... non-coroutine
           function with a cv void return type is equivalent to a return
           with no operand." */
        if (returns.is_void() && returns_pending()) {
            leave_through_scopes({}, b);
        } else if (returns.is_void()) {
            leave(b);
            return_nothing(b);
        } else if (f.is_main()) {
            leave(b);
            b.return_value(
                b.to_piece(b.integer(vir::Type::I32, 0), Scalar::I32));
        } else
            b.trap();
    }
    if (returns_pending())
        finish_returns(b);
    if (failed)
        return;
    if (auto scalar = scalar_of(returns))
        if (!codegen::gen::scalar_is_float(*scalar) && *scalar != Scalar::Ptr &&
            scalar_bytes(*scalar) <= 4)
            back_end.returns_int32(symbol);
    bool made = finish_body(f.where(), built, b);
    /* ([temp.explicit]/2: an explicit instantiation's too, inline or not) */
    bool where_used =
        defined_where_used(f) && f.explicitly() != Explicitly::Instantiated;
    if (!made || as || where_used || !of || context.microsoft_layout())
        return;
    /* a function of external linkage: the variants another unit may call
       are defined with it (an implicit instantiation's: where they are
       used).  [abi:mangling-special-ctor-dtor]: of a class without virtual
       bases the complete object constructor (C1) is the base object
       constructor's (C2) body ([impl.clang]: an alias of it; another copy
       here, the back end making no alias); an inline one's C1 is made where
       it is used, which calls only C2.  (Microsoft's ABI has one symbol,
       and each unit makes what its tables hold) */
    if (structor && !of->has_virtual_bases()) {
        if (f.is_constructor())
            function(f, complete_constructor(f));
        else
            function(f, complete_destructor(*of));
    } else if (f.is_constructor()) {
        (void)constructor_symbol(f, true);
    } else if (structor) {
        (void)destructor_symbol(*of, true);
    }
    if (!f.is_virtual())
        return;
    if (structor)
        (void)deleting_destructor(*of);
    VtableLayout layout({.of = *of,
                         .within = *of,
                         .word = word_bytes(),
                         .at = 0,
                         .is_virtual = false});
    for (const VtableComponent &entry : layout.components)
        if (entry.thunk.any() && entry.function && *entry.function == f)
            (void)thunk_symbol(entry);
}

/* [abi:vague-vtable]: the virtual table with its key function */
void Lowering::key_function_tables(Class c, Function f)
{
    auto key = key_function(c);
    if (!key || *key != f)
        return;
    define_tables(c);
    /* [abi:rtti-layout]: with this one come the type_infos of the
       fundamental types */
    if (c.is_fundamental_type_info() && back_end.rtti())
        fundamental_type_infos();
}

/* [ext:gnu_attributes] naked: the assembly finds the parameters where the
   caller left them, and returns itself */
void Lowering::naked_function(Function f, Statement body)
{
    codegen::gen::Signature nothing;
    vir::Function built{};
    FunctionBuilder b = body_builder(built, nothing);
    debug.define(f, body.where());
    body_block = body;
    if (auto of = f.object_class())
        key_function_tables(*of, f);
    statement(body, b);
    if (failed)
        return;
    if (!b.is_terminated())
        b.trap();
    (void)finish_body(f.where(), built, b);
}

/* [ext:clang_vla]: the bounds the definition's parameters wrote, evaluated
   on entry; they name the declarator's parameters, which are the body's */
void Lowering::parameter_bounds(Function f, FunctionBuilder &b)
{
    auto declarator = f.declarator_scope();
    if (!declarator)
        return;
    auto written = context.parameter_bounds(*declarator);
    if (!written)
        return;
    Scope::Members variable = f.parameter_scope()->begin();
    for (Parameter parameter : f.definition_parameters()) {
        if (!parameter.name)
            continue;
        auto named = declarator->find(*parameter.name);
        auto slot = locals[(*variable).index()];
        if (named && slot)
            place_local(*named, *slot);
        ++variable;
    }
    uint32_t mark = live.size();
    discarded(*written, b);
    end_full_expression(mark, b);
}

/* [basic.scope.param]/1: each named parameter is a variable of the
   function parameter scope, in order: its incoming value stored in its
   own slot (every parameter is read before any other instruction) */
void Lowering::parameter_slots(Function f, const AbiSignature &abi,
                               const OwnedArray<Value> &incoming,
                               FunctionBuilder &b)
{
    /* (the named parameters' variables, in the order of the list) */
    Scope::Members variable = f.parameter_scope()->begin();
    uint32_t at = 0;
    uint32_t mark = live.size();
    for (Parameter parameter : f.definition_parameters()) {
        uint32_t place = abi.places[at++];
        const Passed &p = abi.groups[place].passed;
        uint32_t pieces = abi.groups[place].first_piece;
        if (!parameter.name)
            debug.parameter(parameter.type);
        if (!parameter.name && !destroyed_by_callee(parameter.type) &&
            !suspending.active)
            continue;
        /* an object of class type: the caller's copy in memory, or a
           frame object the pieces (none of an empty class's) are stored
           to */
        if (p.aggregate) {
            Value object;
            if (p.passing.kind == Passing::Kind::Registers) {
                object = temporary(parameter.type, b);
                if (p.passing.pieces)
                    b.store_pieces(p.passing, object,
                                   context.layout(parameter.type)->alignment,
                                   &incoming[pieces]);
            } else {
                object = incoming[pieces];
            }
            if (destroyed_by_callee(parameter.type))
                live.append({.of = parameter.type, .at = object});
            if (suspending.active)
                coroutine_parameters.append(object);
            if (!parameter.name)
                continue;
            place_local(*variable, object);
            debug.parameter(*(*variable).as_variable(), object,
                            p.passing.kind != Passing::Kind::Registers, b);
            ++variable;
            continue;
        }
        Value piece = incoming[pieces];
        Scalar scalar = p.scalar;
        /* [dcl.ref]/5: a reference is bound to an object, which is aligned as its type asks (or as the
           typedef-name that the parameter was written with says) */
        if (auto reference = parameter.type.as_reference()) {
            uint32_t alignment = 1;
            if (auto layout = context.layout(reference->referred()))
                alignment = layout->alignment;
            if (parameter.alias_alignment)
                alignment = std::min(alignment, parameter.alias_alignment);
            b.parameter_is_reference(piece, alignment);
        }
        Value slot;
        if (parameter.name) {
            slot = local_slot(*(*variable).as_variable(), scalar, b);
            debug.parameter(*(*variable).as_variable(), slot, false, b);
        } else {
            slot = b.slot(scalar_bytes(scalar), scalar_bytes(scalar));
        }
        if (suspending.active)
            coroutine_parameters.append(slot);
        b.store({.address = slot,
                 .scalar = scalar,
                 .align = scalar_bytes(scalar),
                 .is_volatile = parameter.type.is_volatile()},
                b.from_piece(piece, scalar));
        if (!parameter.name)
            continue;
        if (parameter.object_size)
            sized_parameter(*(*variable).as_variable(), parameter.object_size,
                            incoming[abi.groups[place + 1].first_piece], b);
        ++variable;
    }
    /* [impl.clang]: the Microsoft ABI's are destroyed in the order of the
       list */
    if (context.microsoft_layout())
        for (uint32_t end = live.size(); mark + 1 < end; mark++, end--)
            std::swap(live[mark], live[end - 1]);
    parameters_live = live.size();
}

void Lowering::sized_parameter(Variable of, uint8_t object_size, Value size,
                               FunctionBuilder &b)
{
    Value slot = b.slot(8, 8);
    b.store({.address = slot, .scalar = Scalar::U64, .align = 8},
            b.from_piece(size, Scalar::U64));
    sized_parameters.append(
        {.of = of.index(), .object_size = object_size, .size = slot});
}

/* [ext:gnu_attributes]: what __builtin_object_size(`pointer`, kind)
   reads where `pointer` names a sized parameter of a type that answers it:
   the same, or 0 for 1 and 3 for 2 */
Optional<Value> Lowering::passed_size(Expression pointer, uint64_t kind,
                                      FunctionBuilder &b)
{
    while (pointer.kind() == ExpressionKind::Conversion ||
           pointer.kind() == ExpressionKind::LvalueToRvalue)
        pointer = pointer.operand();
    if (pointer.kind() != ExpressionKind::Name ||
        !pointer.named().as_variable())
        return none_value;
    DeclarationIndex named = pointer.named().index();
    for (const SizedParameter &sized : sized_parameters) {
        if (sized.of != named)
            continue;
        uint64_t from = Parameter::object_size_type(sized.object_size);
        if (from != kind && !(from == 0 && kind == 1) &&
            !(from == 3 && kind == 2))
            return none_value;
        return b.load(
            {.address = sized.size, .scalar = Scalar::U64, .align = 8});
    }
    return none_value;
}

/* the size a call gives for `argument` of a sized parameter */
Value Lowering::object_size_argument(Expression argument, uint8_t object_size,
                                     FunctionBuilder &b)
{
    uint64_t kind = Parameter::object_size_type(object_size);
    if (auto passed = passed_size(argument, kind, b))
        return *passed;
    int64_t size = -1;
    if (kind & 2)
        size = 0;
    EvaluationResult result = folding.object_bytes(argument, kind);
    if (result.status == EvaluationStatus::Unsupported)
        context.not_yet(result.unsupported_at.value_or(argument.where()),
                        result.subclause, result.what);
    if (result.status == EvaluationStatus::Value)
        size = static_cast<int64_t>(result.value.low);
    return b.integer(vir::Type::I64, size);
}

/* a slot of the frame for a local variable held in `scalar` */
Value Lowering::local_slot(Variable v, Scalar scalar, FunctionBuilder &b)
{
    uint32_t alignment =
        std::max(scalar_bytes(scalar), v.symbol_attributes().alignment);
    Value slot = b.slot(scalar_bytes(scalar), alignment);
    place_local(v, slot);
    return slot;
}

/* the fold of `e`, the value its code would compute (no diagnostics; a
   node with none is not walked again) */
/* the value the evaluation of `e` made, as it is held at run time */
Optional<int64_t> Lowering::modelled_value(Expression e,
                                           const EvaluationResult &result)
{
    if (result.status != EvaluationStatus::Value ||
        points_to_member_function(e.type()) || !in_one_word(e.type(), result))
        return none_value;
    return held_value(e.type(), word_of(e.type(), result.value));
}

/* whether the value of a `type` of two words is one the low word says: a
   __int128's high word extends it (a floating value's never does) */
bool Lowering::in_one_word(Type type, const EvaluationResult &result) const
{
    FundamentalType which = type.representation();
    if (is_big_integer(which))
        return false;
    if (!has_two_words(which))
        return true;
    /* (a long double that is a double, else one no word holds) */
    if (type.is_floating_point())
        return scalar_of(type).has_value();
    uint64_t extension = 0;
    if (context.is_signed(which) && static_cast<int64_t>(result.value.low) < 0)
        extension = UINT64_MAX;
    return result.value.high == extension;
}

/* the word a scalar of `type` holds of a constant of the model, whose
   floating values of two words are binary128's */
uint64_t Lowering::word_of(Type type, ConstantValue value) const
{
    if (!type.is_floating_point() ||
        !has_two_words(type.atomic_value().representation()))
        return value.low;
    /* (a NaN keeps its payload, and signals if it did) */
    return common::softfloat_to_kept(
        context.binary128_of(value, type.representation()));
}

/* the constant `value` of scalar type `type` as it is held at run time */
int64_t Lowering::held_value(Type type, uint64_t value)
{
    if (type.as_member_pointer())
        return data_member_offset(type, value);
    return static_cast<int64_t>(value);
}

Optional<int64_t> Lowering::constant(Expression e)
{
    return modelled_value(e, folding.evaluate(e));
}

Optional<int64_t> Lowering::initializer_constant(Expression e)
{
    return modelled_value(e, initialization.evaluate(e));
}

bool Lowering::designates_function(Expression e)
{
    if (!e.type().as_pointer())
        return false;
    /* (the fold of the code's values makes no addresses) */
    EvaluationResult held = initialization.evaluate(e);
    return held.status == EvaluationStatus::Value &&
           ConstantAddress::from_value(held.value.low).base() ==
               ConstantAddress::Base::Function;
}

void Lowering::statement(Statement s, FunctionBuilder &b)
{
    /* (what follows a jump is not reached: not built, but for what a jump
       leads into) */
    if (failed)
        return;
    if (b.is_terminated() && !holds_label(s)) {
        if (s.kind() == StatementKind::Declaration)
            unreached_variables(s, b);
        return;
    }
    /* (a declaration's variables and what a label labels have places of
       their own) */
    if (s.kind() != StatementKind::Compound &&
        s.kind() != StatementKind::Declaration &&
        s.kind() != StatementKind::Case)
        debug.place(s.where(), b);
    switch (s.kind()) {
    case StatementKind::Compound: {
        uint32_t mark = live.size();
        uint64_t bytes = block_bytes;
        /* (the function's own block is the function's scope) */
        bool scoped = !(body_block == s);
        if (scoped)
            debug.enter();
        for (Statement inner : s.statements())
            statement(inner, b);
        if (live.size() > mark && !b.is_terminated())
            debug.place(context.closing_brace(s.where()), b);
        /* [stmt.return]/2: flowing off the function's end is a return */
        if (!scoped && !b.is_terminated() && returns_pending() &&
            has_to_destroy(mark, false) && lowered &&
            lowered->return_type().is_void())
            leave_through_scopes({}, b);
        /* [stmt.dcl]/2: "Variables with automatic storage duration
           declared in the block are destroyed on exit from the block" */
        end_scope(mark, b);
        if (scoped)
            debug.leave();
        block_bytes = bytes;
        return;
    }
    /* [stmt.if]/1: "If the condition yields true the first substatement
       is executed.  If the else part of the selection statement is present
       and the condition yields false, the second substatement is
       executed."  /3: the init-statement's objects are the statement's,
       destroyed after it; the condition is a full-expression
       ([intro.execution]/5) */
    case StatementKind::If: {
        using codegen::gen::Label;
        uint32_t mark = live.size();
        DebugBlock block(debug);
        if (auto init = s.init_statement())
            statement(*init, b);
        /* [impl.clang]: of a constant one the substatement chosen alone,
           unless a jump leads into the other */
        if (auto known = decided(s.condition())) {
            Optional<Statement> taken = s.then_statement();
            Optional<Statement> skipped = s.else_statement();
            if (!*known)
                std::swap(taken, skipped);
            if (!skipped || !holds_label(*skipped)) {
                if (taken)
                    substatement(*taken, b);
                end_scope(mark, b);
                return;
            }
        }
        Label then = b.label();
        Label otherwise = b.label();
        Label joined = b.label();
        Optional<bool> expected;
        if (s.likelihood() != Likelihood::Unknown && !back_end.is_unoptimized())
            expected = s.likelihood() == Likelihood::Likely;
        branch_condition(s.condition(), true, then, otherwise, b, expected);
        if (failed)
            return;
        b.place(then);
        substatement(s.then_statement(), b);
        if (!b.is_terminated())
            b.branch(joined);
        b.place(otherwise);
        if (auto second = s.else_statement())
            substatement(*second, b);
        b.place(joined);
        end_scope(mark, b);
        return;
    }
    case StatementKind::While:
    case StatementKind::Do:
    case StatementKind::For:
        loop(s, b);
        return;
    case StatementKind::Try:
        try_statement(s, b);
        return;
    case StatementKind::Handler:
        VBUG("a handler lowered outside its try block");
    case StatementKind::Switch:
        switch_statement(s, b);
        return;
    case StatementKind::Case:
        case_label(s, b);
        return;
    case StatementKind::Label:
        place_label(s.label(), b);
        statement(s.labeled(), b);
        return;
    /* [ext:gnu_local_labels]: it declares a name */
    case StatementKind::LocalLabel:
        statement(s.labeled(), b);
        return;
    case StatementKind::Goto:
        goto_label(s.label(), b);
        return;
    /* [ext:gnu_labels_as_values] */
    case StatementKind::ComputedGoto: {
        Value target = expression(*s.operand(), b);
        if (!failed)
            b.indirect_branch(target);
        return;
    }
    case StatementKind::Assembly:
        AssemblyLowering(*this, b, s).statement();
        return;
    case StatementKind::RangeFor:
        VBUG("a template's range-based for lowered");
    /* [dcl.attr.fallthrough]: a null statement */
    case StatementKind::Fallthrough:
        return;
    case StatementKind::Assume:
        assume(*s.operand(), b);
        return;
    case StatementKind::Break:
        jump_out(true, b);
        return;
    case StatementKind::Continue:
        jump_out(false, b);
        return;
    /* [dcl.pre]/6: it declares nothing (a pattern's alone is kept) */
    case StatementKind::StaticAssert:
        return;
    /* [stmt.dcl]/2: "Variables with automatic storage duration are
       initialized each time their declaration-statement is executed" */
    case StatementKind::Declaration:
        for (Variable v : s.variables()) {
            debug.place(v.where(), b);
            local_variable(v, b);
        }
        return;
    /* [stmt.expr]/1: the expression is evaluated for its effects */
    case StatementKind::Expression:
        if (auto operand = s.operand()) {
            uint32_t mark = live.size();
            discarded(*operand, b);
            end_full_expression(mark, b);
        }
        return;
    case StatementKind::Return: {
        /* (what `leave` destroyed is no longer live in the statements after
           this one, reached by a label) */
        uint32_t mark = live.size();
        if (suspending.active)
            coroutine_return(s, b);
        else if (s.is_musttail())
            tail_return(s, b);
        else
            return_statement(s, b);
        live.resize(mark);
        return;
    }
    }
}

void Lowering::return_statement(Statement s, FunctionBuilder &b)
{
    /* [stmt.return]/2: the operand copy-initializes the result; one of
       type void is evaluated, then the function returns */
    /* [stmt.jump]/2: "On exit from a scope (however accomplished),
       objects with automatic storage duration ... that have been
       constructed in that scope are destroyed in the reverse order of
       their construction", after the result is initialized
       ([stmt.return]/3) */
    auto operand = s.operand();
    if (!operand) {
        if (return_is_shared(false)) {
            leave_through_scopes({}, b);
            return;
        }
        leave(b);
        return_nothing(b);
        return;
    }
    if (operand->type().is_void()) {
        uint32_t mark = live.size();
        discarded(*operand, b);
        if (!failed && return_is_shared(false)) {
            end_scope(mark, b);
            if (!b.is_terminated())
                leave_through_scopes({}, b);
            return;
        }
        leave(b);
        if (!failed)
            return_nothing(b);
        return;
    }
    /* [dcl.init]/17.6.1: an object of class type is made in the
       caller's object, or in a frame object whose pieces are returned */
    if (returned.aggregate) {
        const Passing &p = returned.passing;
        Value at = result_object.value_or(Value{});
        /* [class.copy.elision]/1.1: the variable is the result object,
           not destroyed here (the others are) */
        if (auto named = returned_variable(*operand);
            named && is_elided(*named)) {
            if (return_is_shared(true)) {
                leave_through_scopes({.returns_elided = true}, b);
                return;
            }
            leave(b, true);
            std::array<Value, 4> pieces{};
            if (p.kind == Passing::Kind::Registers && !failed)
                b.load_pieces(p, at, p.align, pieces.data());
            if (!failed)
                return_class(p, pieces.data(), b);
            return;
        }
        if (in_statement_expression && !elided.empty())
            refuse(s.where(), "class.copy.elision",
                   "a return in a statement expression beside a variable "
                   "made in the result object");
        bool shared = return_is_shared(false);
        if (!result_object && shared)
            at = return_slot(p.size, p.align, b);
        else if (!result_object)
            at = temporary(lowered->return_type(), b);
        uint32_t mark = live.size();
        initialize_object(*operand, at, false, b);
        if (shared && !failed) {
            end_scope(mark, b);
            if (!b.is_terminated())
                leave_through_scopes({}, b);
            return;
        }
        std::array<Value, 4> pieces{};
        if (p.kind == Passing::Kind::Registers)
            b.load_pieces(p, at, p.align, pieces.data());
        leave(b);
        if (!failed)
            return_class(p, pieces.data(), b);
        return;
    }
    /* [dcl.init.ref]: a reference result is bound to the operand's
       glvalue: its address is returned */
    Scalar scalar = *scalar_of(lowered->return_type());
    uint32_t mark = live.size();
    Value value = initial_value(lowered->return_type(), *operand, b);
    if (!failed && !b.is_terminated() && return_is_shared(false)) {
        store_returned(value, scalar, b);
        end_scope(mark, b);
        leave_through_scopes({}, b);
        return;
    }
    leave(b);
    if (!failed)
        return_scalar(value, scalar, b);
}

void Lowering::return_scalar(Value value, Scalar scalar, FunctionBuilder &b)
{
    if (lowered_through && lowered_through->adjusts_result()) {
        return_null(lowered->return_type(), value, b);
        value = adjusted(value, lowered_through->result_constant,
                         lowered_through->result_entry, true, b);
    }
    b.return_scalar(value, scalar);
}

/* a return leaves by the way that the function's other returns take: there is
   something to destroy on it.  (Not where the handlers of a function-try-block
   are inside the function's own end.) */
bool Lowering::return_is_shared(bool result_made) const
{
    return !suspending.active && lowered && body_block &&
           body_block->kind() != StatementKind::Try &&
           (has_to_destroy(0, result_made) ||
            (lowered->name().is_destructor() && !subobjects_destroyed));
}

bool Lowering::returns_pending() const
{
    for (const PendingGoto &jump : pending_gotos)
        if (jump.returns())
            return true;
    return false;
}

Value Lowering::return_slot(uint64_t size, uint32_t align, FunctionBuilder &b)
{
    if (!returned_in)
        returned_in =
            b.slot(size, align, INT64_MIN, slot_holds(lowered->return_type()));
    return *returned_in;
}

void Lowering::store_returned(Value v, Scalar scalar, FunctionBuilder &b)
{
    const uint32_t size = scalar_bytes(scalar);

    b.store({.address = return_slot(size, size, b),
             .scalar = scalar,
             .align = size},
            v);
}

/* the end of the function for the returns that destroy objects: those, then
   the result */
void Lowering::finish_returns(FunctionBuilder &b)
{
    leave_by_gotos(0, b);
    for (const PendingGoto &jump : pending_gotos)
        b.place(jump.at);
    pending_gotos.resize(0);
    leave_subobjects(b);
    if (failed)
        return;
    if (lowered->return_type().is_void()) {
        return_nothing(b);
        return;
    }
    if (returned.aggregate) {
        const Passing &p = returned.passing;
        std::array<Value, 4> pieces{};
        if (p.kind == Passing::Kind::Registers)
            b.load_pieces(p,
                          result_object.value_or(returned_in.value_or(Value{})),
                          p.align, pieces.data());
        return_class(p, pieces.data(), b);
        return;
    }
    const Scalar scalar = *scalar_of(lowered->return_type());
    const uint32_t size = scalar_bytes(scalar);
    return_scalar(
        b.load({.address = *returned_in, .scalar = scalar, .align = size}),
        scalar, b);
}

/* -ftrivial-auto-var-init=zero: an automatic variable whose value is not a
   constant is zeros before its initialization, as clang does it */
bool Lowering::zeroed_first(Variable v) const
{
    return back_end.zeroes_variables() &&
           !asked_of(v).asks(SymbolRequest::Uninitialized);
}

/* ... `bytes` taken from the stack */
Value Lowering::zeroed_allocation(Value bytes, FunctionBuilder &b)
{
    Value at = b.stack_allocate(bytes);
    if (!back_end.zeroes_variables())
        return at;
    std::array<Value, 3> given = {at, b.integer(vir::Type::I32, 0), bytes};
    (void)runtime_call("memset", {given.data(), 3}, Scalar::Ptr, false, b);
    return at;
}

/* [basic.stc.auto]: a local variable's object, a slot of the frame */
void Lowering::local_variable(Variable v, FunctionBuilder &b)
{
    if (v.binding())
        return;
    /* [ext:clang_vla]: what its declarator wrote, evaluated here */
    if (auto written = context.written_bounds(v)) {
        uint32_t mark = live.size();
        discarded(*written, b);
        end_full_expression(mark, b);
    }
    if (v.storage_duration() == StorageDuration::Static) {
        static_local(v, b);
        return;
    }
    automatic_variable(v, b);
    /* [ext:gnu_attributes]: made after its destructor's entry, so run
       before it */
    auto asked = v.symbol_attributes().cleanup;
    if (!asked || failed)
        return;
    Function cleanup = *context.declaration(*asked).as_function();
    live.append({.of = v.type(),
                 .at = *locals[v.index()],
                 .kind = LiveObject::Kind::Cleanup,
                 .function = cleanup});
}

void Lowering::run_cleanup(const LiveObject &entry, FunctionBuilder &b)
{
    Function f = *entry.function;
    codegen::gen::Signature signature;
    signature.parameter(Scalar::Ptr);
    Value callee = b.symbol_address(function_symbol(f).reference());
    Value address = b.to_piece(entry.at, Scalar::Ptr);
    before_call(!non_throwing(f), b);
    (void)b.call(callee, signature, &address, 1, Scalar::I32, false);
    b.unwind_to({});
}

/* where the object of a variable held in memory is: [class.copy.elision]/1.1
   the function's result, or a slot of the frame */
Value Lowering::variable_object(Variable v, FunctionBuilder &b)
{
    bool in_result = is_elided(v);
    Value object;
    if (in_result)
        object = *result_object;
    else
        object = object_slot(v, b);
    place_local(v, object);
    debug.variable(v, object, in_result, b);
    return object;
}

/* -fmerge-all-constants: whether the constant `v`, constexpr or a const POD,
   is a read-only object, which its name designates from now on */
bool Lowering::merged_local(Variable v)
{
    /* ([ext:gnu_attributes]: a cleanup is given the object of its scope) */
    if (!is_mergeable(v.type()) || is_elided(v) ||
        v.symbol_attributes().cleanup)
        return false;
    /* (a constructor's body is lowered twice) */
    if (symbols[v.index()])
        return true;
    auto initializer = v.initializer();
    if (!initializer)
        return false;
    if (auto c = v.type().element_type().as_class();
        c && !v.is_constexpr() &&
        (!c->is_standard_layout() || !c->has_trivial_default() ||
         c->has_nontrivial_copy()))
        return false;
    uint32_t alignment = context.layout(v.type())->alignment;
    Optional<Symbol> merged;
    if (v.is_constexpr() && v.constant_state() == ConstantState::Constant)
        merged = constant_object(static_cast<uint32_t>(v.constant_value()),
                                 alignment, v.where());
    else
        merged = merged_constant(v.type(), *initializer);
    if (!merged)
        return false;
    if (auto asked = v.object_alignment(context); asked && *asked > alignment)
        back_end.align(*merged, static_cast<uint32_t>(*asked));
    symbols[v.index()] = *merged;
    return true;
}

void Lowering::automatic_variable(Variable v, FunctionBuilder &b)
{
    if (merged_local(v))
        return;
    /* [dcl.constexpr]/10: the value its constant evaluation found; a const
       integer's too, whose initializer may name an immediate function */
    if (v.constant_state() == ConstantState::Constant &&
        (v.is_constexpr() || v.is_potentially_constant())) {
        constant_local(v, b);
        return;
    }
    if (v.type().is_variably_sized()) {
        variable_length_array(v, b);
        return;
    }
    /* (the copy of an array ends the full-expression that names the array) */
    uint32_t mark = copied_array.value_or(live.size());
    copied_array = none_value;
    if (held_in_memory(v.type()) || v.type().as_array()) {
        if (!context.layout(v.type())) {
            refuse(v.where(), "basic.stc.auto",
                   "lowering a local of this type");
            return;
        }
        Value object = variable_object(v, b);
        if (auto layout = context.layout(v.type());
            layout->size && zeroed_first(v))
            b.fill(object, layout->alignment, 0, layout->size);
        /* [dcl.init]/7: default-initialized by the default constructor, or
           of an indeterminate value (/12) */
        if (auto initializer = v.initializer();
            initializer && v.type().is_volatile() && v.type().as_vector())
            initialize(v.type(), *initializer, object, true, b);
        else if (initializer) {
            initialize_object(*initializer, object, true, b);
            write_volatile(v.type(), *initializer, object, b);
        } else
            default_initialize(v.type(), object, b);
        end_full_expression(mark, b);
        if (!trivially_destructible(v.type()))
            live.append(
                {.of = v.type(), .at = object, .is_result = is_elided(v)});
        return;
    }
    Optional<Scalar> scalar = scalar_of(v.type());
    if (!scalar) {
        refuse(v.where(), "basic.stc.auto", "lowering a local of this type");
        return;
    }
    Value slot = local_slot(v, *scalar, b);
    debug.variable(v, slot, false, b);
    if (zeroed_first(v))
        b.fill(slot, scalar_bytes(*scalar), 0, scalar_bytes(*scalar));
    if (auto initializer = v.initializer())
        initialize(v.type(), *initializer, slot, !v.is_copied_array(), b);
    /* (a parameter object is no temporary) */
    if (v.keeps_temporaries())
        for (uint32_t i = mark; i < live.size(); i++)
            live[i].extended = live[i].extended ||
                               (!live[i].unwinding_only && !live[i].parameter);
    if (v.is_copied_array())
        copied_array = mark;
    else
        end_full_expression(mark, b);
}

/* whether `initializer` stores every element of the array `type` as a scalar,
   a volatile one by a volatile store: not zeros, which fill the rest */
bool Lowering::stores_each_element(Type type, Expression initializer)
{
    auto array = type.as_array();
    if (!array)
        return scalar_of(type) && !held_in_memory(type);
    if (initializer.kind() != ExpressionKind::Aggregate) /* (a string's copy) */
        return false;
    uint32_t given = initializer.argument_count();
    if (!given || (array->bound() > given &&
                   is_zero_initializer(initializer.argument(given - 1))))
        return false;
    bool each = true;
    for (Expression element : initializer.arguments())
        each = each && stores_each_element(array->element(), element);
    return each;
}

/* [intro.execution]/7: a volatile object, made at `at` by plain stores, is
   written by volatile ones, but not what a constructor or a function made
   ([class.ctor]/5: "const and volatile semantics (9.2.8.1) are not applied
   on an object under construction"); at -O0 no store is dropped */
void Lowering::write_volatile(Type type, Expression initializer, Value at,
                              FunctionBuilder &b)
{
    Type element = type;
    while (auto array = element.as_array())
        element = array->element();
    if (!element.is_volatile() || back_end.is_unoptimized() ||
        initializer.is_call() ||
        initializer.kind() == ExpressionKind::Construct ||
        stores_each_element(type, initializer))
        return;
    ObjectLayout layout = *context.layout(type);
    b.write_volatile(at, layout.alignment, layout.size);
}

/* the value of the constant `v`, which is no object of the constant evaluation
   (kept_constant), stored in the object at `at` */
void Lowering::store_constant(Variable v, Value at, FunctionBuilder &b)
{
    Type type = v.type();
    if (is_half(wide_kind(type))) {
        store_wide_constant(at, ConstantValue::of(v.constant_value()), type, b);
        return;
    }
    if (points_to_member_function(type)) {
        store_member_function(
            type, member_function_words(type, v.constant_value()), at, b);
        return;
    }
    Scalar scalar = *scalar_of(type);
    Value stored;
    if (scalar == Scalar::Ptr)
        stored = address_value(v.constant_value(), v.where(), b);
    else
        stored =
            constant_value(scalar, held_value(type, v.constant_value()), b);
    b.store({.address = at,
             .scalar = scalar,
             .align = scalar_bytes(scalar),
             .is_volatile = type.is_volatile()},
            stored);
}

/* whether a constant of `type` is held in an object of its own (one of two
   words is, whatever holds it) */
bool Lowering::is_object_constant(Type type)
{
    return !scalar_of(type) ||
           is_held_in_object(type.atomic_value().representation());
}

/* ... and that object is one the constant evaluation kept */
bool Lowering::is_kept_constant(Type type)
{
    return is_object_constant(type) && !is_half(wide_kind(type)) &&
           !points_to_member_function(type);
}

/* [basic.def.odr]/4: a lambda or a local class that reads the constant `v` of
   the function around it does not capture it: an object of its value */
Value Lowering::uncaptured_constant(Variable v, FunctionBuilder &b)
{
    ObjectLayout layout = *context.layout(v.type());
    if (is_kept_constant(v.type()))
        return b.symbol_address(
            constant_object(static_cast<uint32_t>(v.constant_value()),
                            layout.alignment, v.where())
                .reference());
    Value object = b.slot(layout.size, layout.alignment);
    store_constant(v, object, b);
    return object;
}

/* a constexpr variable of a block, whose value is found */
void Lowering::constant_local(Variable v, FunctionBuilder &b)
{
    Type type = v.type();
    if (!is_object_constant(type)) {
        Value slot = local_slot(v, *scalar_of(type), b);
        debug.variable(v, slot, false, b);
        store_constant(v, slot, b);
        return;
    }
    Value object = variable_object(v, b);
    if (!is_kept_constant(type)) {
        store_constant(v, object, b);
        return;
    }
    copy_constant(static_cast<uint32_t>(v.constant_value()), object, v.where(),
                  b, context.layout(type)->size);
    if (!trivially_destructible(type))
        live.append({.of = type, .at = object, .is_result = is_elided(v)});
}

/* [class.default.ctor]/4: "the implicitly-defined default constructor
   performs the set of initializations of the class that would be performed
   by a user-written default constructor for that class with no
   ctor-initializer and an empty compound-statement"; a declared one is
   called */
void Lowering::default_initialize(Class c, Value at, FunctionBuilder &b,
                                  Optional<BaseSubobject> base)
{
    /* [expr.const]/13: of an immediate constructor, the value its immediate
       invocation was evaluated to */
    auto construction = c.default_construction();
    if (construction && construction->kind() != ExpressionKind::Construct) {
        initialize(Type::of_class(c), *construction, at, false, b);
        return;
    }
    if (c.default_constructor_is_implicit()) {
        if (!c.has_trivial_default_constructor())
            call_structor(implicit_member(c, false, !base), false, at, b,
                          default_construction_throws(c), base,
                          hidden_parameter(c, false, !base));
        return;
    }
    if (!construction) {
        refuse(c.where(), "class.default.ctor",
               "lowering this default-initialization");
        return;
    }
    /* [dcl.fct.default]/9: "A default argument is evaluated each time the
       function is called with no argument for the corresponding parameter" */
    (void)call(*construction, b, at, base);
}

/* [class.dtor]/15: "A destructor is invoked implicitly ... for a
   constructed object with automatic storage duration ... when the block
   in which an object is created exits"; a trivial one, never */
void Lowering::destroy(Class c, Value at, FunctionBuilder &b,
                       Optional<BaseSubobject> base)
{
    if (c.has_nontrivial_destructor())
        call_structor(destructor_symbol(c, !base), true,
                      destructor_object(c, at, !base, b), b,
                      destruction_throws(c), base,
                      hidden_parameter(c, true, !base));
}

/* `this` as the destructor of `c` is given it: Microsoft's ??_D, of a
   complete object with virtual bases, takes the object */
Value Lowering::destructor_object(Class c, Value at, bool complete,
                                  FunctionBuilder &b)
{
    if (!context.microsoft_layout() || !c.virtual_destructor_slot() ||
        (complete && c.has_virtual_bases()))
        return at;
    return b.offset(at, given_past(c, c.destructor()));
}

void Lowering::leave(FunctionBuilder &b, bool result_made)
{
    destroy_live(0, live.size(), b, result_made);
    leave_subobjects(b);
}

/* ... a destructor's, the object's parts, once its body is left */
void Lowering::leave_subobjects(FunctionBuilder &b)
{
    if (lowered && lowered->name().is_destructor() && !subobjects_destroyed)
        destroy_subobjects(*lowered->object_class(), *this_value, b);
}

/* [class.dtor]/14: "After executing the body of the destructor and
   destroying any objects with automatic storage duration allocated within
   the body, a destructor for class X calls the destructors for X’s direct
   non-variant non-static data members, the destructors for X’s
   non-virtual direct base classes", "in the reverse order of the
   completion of their constructor" */
void Lowering::destroy_subobjects(Class c, Value at, FunctionBuilder &b)
{
    /* (a union has only variant members) */
    if (c.key() == ClassKey::Union)
        return;
    OwnedArray<DataMember> members;
    for (Declaration d : c.members())
        if (auto member = d.as_data_member(); member &&
                                              c.key() != ClassKey::Union &&
                                              !member->is_anonymous_union())
            members.append(*member);
    /* [except.ctor]/3: the ones left are destroyed when one throws */
    Restore<Optional<uint32_t>> depth(unwinding_depth,
                                      subobjects_from + guarded_subobjects(c));
    for (DataMember member : std::views::reverse(members)) {
        if (trivially_destructible(member.type()))
            continue;
        unwinding_depth = *unwinding_depth - 1;
        destroy(member.type(), element_address(at, member.offset(), b), b);
    }
    for (BaseClass base : std::views::reverse(c.bases())) {
        if (base.virtual_ || !base.base.has_nontrivial_destructor())
            continue;
        Value place = at;
        if (base.offset)
            place = b.offset(at, static_cast<int64_t>(base.offset));
        unwinding_depth = *unwinding_depth - 1;
        destroy(base.base, place, b,
                base_subobject(c, base.base, base.offset, b));
    }
}

/* a call of a constructor without parameters, or a destructor, for the
   object at `at` */
void Lowering::call_structor(Symbol structor, bool destructor, Value at,
                             FunctionBuilder &b, bool may_throw,
                             Optional<BaseSubobject> base,
                             CallShape::Hidden hidden)
{
    std::array<Value, 2> arguments = {b.to_piece(at, Scalar::Ptr), Value{}};
    uint32_t count = 1;
    if (hidden != CallShape::Hidden::None)
        arguments[count++] = hidden_argument(hidden, base, b);
    AbiSignature abi;
    abi_signature({.member = true,
                   .returns_object = structor_returns_object(destructor),
                   .hidden = hidden},
                  abi);
    Value callee = b.symbol_address(structor.reference());
    before_call(may_throw, b);
    (void)b.call(callee, abi.signature, arguments.data(), count,
                 abi.result.scalar, abi.has_result);
    b.unwind_to({});
}

/* [abi:vtable-ctor-vtt]: a base with virtual bases of its own is given its
   sub-VTT, in the VTT of the class itself or, in a base object constructor
   or destructor, in the one given */
Lowering::BaseSubobject Lowering::base_subobject(Class c, Class base,
                                                 uint64_t offset,
                                                 FunctionBuilder &b)
{
    if (!base.has_virtual_bases() || context.microsoft_layout())
        return {};
    Value vtt;
    if (vtt_value)
        vtt = *vtt_value;
    else
        vtt = b.symbol_address(vtt_symbol(c).reference());
    uint32_t index = *VttLayout(c, word_bytes()).sub_vtt(base, offset);
    return {.vtt = b.offset(vtt, int64_t{word_bytes()} * index),
            .most_derived = none_value};
}

/* whether evaluating `e` may read `this` (a statement expression: it may) */
static bool uses_this(Expression e)
{
    if (e.kind() == ExpressionKind::This ||
        e.kind() == ExpressionKind::StatementExpression)
        return true;
    for (Expression operand : e.operands())
        if (uses_this(operand))
            return true;
    return false;
}

void Lowering::initialize_base(Class of, Class base, Value at,
                               const BaseSubobject &subobject,
                               Optional<Function> constructor, bool direct,
                               FunctionBuilder &b)
{
    Optional<Expression> initializer;
    if (constructor && direct)
        initializer = constructor->direct_base_initializer(base);
    else if (constructor)
        initializer = constructor->member_initializer(base);
    if (!initializer)
        initializer = of.base_construction_in(base, constructor);
    /* [class.cdtor]/3: `this` may be converted to a pointer to a base class
       once the constructor has started; a virtual base is found through the
       virtual table ([abi:vtable-components]), so its pointer is stored
       already */
    if (initializer && of.has_virtual_bases() && uses_this(*initializer))
        store_vtable_pointers(of, *this_value, vtt_value, b);
    uint32_t mark = live.size();
    Restore<Optional<Expression>> from(constructing_from, initializer);
    if (initializer)
        initialize_object(*initializer, at, false, b, subobject);
    else
        default_initialize(base, at, b, subobject);
    end_full_expression(mark, b);
    constructed(Type::of_class(base), at, subobject);
}

/* [class.base.init]/9: "In a non-delegating constructor, if a given
   potentially constructed subobject is not designated by a
   mem-initializer-id ... then if the entity is a non-static data member
   that has a default member initializer, the entity is initialized from
   its default member initializer; otherwise ... the entity is
   default-initialized"; /13: "direct base classes are initialized in
   declaration order as they appear in the base-specifier-list ... Then,
   non-static data members are initialized in the order they were declared
   in the class definition".  `this` is the object's address while the
   initializers are evaluated */
void Lowering::initialize_subobjects(Class c, Value at,
                                     Optional<Function> constructor,
                                     bool complete, FunctionBuilder &b)
{
    Optional<Value> outer = this_value;
    this_value = at;
    /* [class.base.init]/6: a delegating constructor: "the target
       constructor is selected by overload resolution and executed" */
    if (constructor)
        if (auto target = constructor->member_initializer(c)) {
            Optional<BaseSubobject> base;
            if (!complete)
                base = BaseSubobject{.vtt = vtt_value,
                                     .most_derived = most_derived};
            uint32_t mark = live.size();
            initialize_object(*target, at, false, b, base);
            end_full_expression(mark, b);
            /* [except.ctor]/4: "if the compound-statement of the
               function-body of a delegating constructor for an object exits
               via an exception, the object's destructor is invoked" */
            constructed(Type::of_class(c), at, base);
            this_value = outer;
            return;
        }
    OwnedArray<Class> order;
    if (complete || most_derived)
        construction_order(c, order);
    /* (Microsoft's: one constructor, told which it is, and so what an
       exception destroys) */
    Optional<codegen::gen::Label> others;
    OwnedArray<Value> places;
    for (Class base : order)
        places.append(
            b.offset(at, static_cast<int64_t>(c.virtual_base(base)->offset)));
    uint32_t first_virtual = live.size();
    if (most_derived) {
        complete = true;
        others = b.label();
        codegen::gen::Label whole = b.label();
        b.branch_if(b.compare(codegen::gen::Compare::Ne, *most_derived,
                              b.integer(vir::Type::I32, 0), false),
                    whole, *others);
        b.place(whole);
        store_base_tables(c, at, b);
    }
    if (complete && c.has_virtual_bases()) {
        for (uint32_t i = 0; i < order.size(); i++)
            initialize_base(c, order[i], places[i],
                            base_subobject(c, order[i],
                                           c.virtual_base(order[i])->offset, b),
                            constructor, false, b);
    }
    if (others) {
        (void)flag_conditional_temporaries(first_virtual, b);
        codegen::gen::Label joined = b.label();
        b.branch(joined);
        b.place(*others);
        clear_conditional_flags(first_virtual, live.size(), b);
        b.branch(joined);
        b.place(joined);
    }
    for (BaseClass base : c.bases()) {
        if (base.virtual_)
            continue;
        Value place = at;
        if (base.offset)
            place = b.offset(at, static_cast<int64_t>(base.offset));
        initialize_base(
            c, base.base, place, base_subobject(c, base.base, base.offset, b),
            constructor, static_cast<bool>(c.virtual_base(base.base)), b);
    }
    /* [class.cdtor]/4: after the bases, before the members */
    store_vtable_pointers(c, at, vtt_value, b);
    initialize_members(c, at, constructor, b);
    this_value = outer;
}

/* the non-static data members of `c`, those of an anonymous union or struct
   as `c`'s own ([class.union.anon]/1) */
void Lowering::initialize_members(Class c, Value at,
                                  Optional<Function> constructor,
                                  FunctionBuilder &b)
{
    ConstructedMembers members(c, constructor);
    while (auto found = members.next()) {
        DataMember member = found->member;
        Value place = at;
        if (member.offset())
            place = b.offset(at, static_cast<int64_t>(member.offset()));
        if (found->anonymous) {
            initialize_members(*found->anonymous, place, constructor, b);
            continue;
        }
        if (found->uninstantiated)
            refuse(member.where(), "temp.inst",
                   "a default member initializer not instantiated");
        if (!found->initializer && c.key() == ClassKey::Union)
            continue;
        /* [intro.execution]/5: each initializer a full-expression */
        uint32_t mark = live.size();
        /* [expr.prim.this]/3: `this` in a default member initializer is of
           the class the member is of, an anonymous one too */
        Optional<Value> object = this_value;
        if (found->by_default)
            this_value = at;
        Type type = member.type();
        Restore<Optional<Expression>> from(constructing_from,
                                           found->initializer);
        if (found->initializer)
            initialize_member(member, *found->initializer, place,
                              found->keeps_temporaries(), b);
        else
            default_initialize(type, place, b);
        this_value = object;
        end_full_expression(mark, b);
        constructed(type, place);
    }
}

/* [ext:clang_vla]: the bound `e` of a variable length array, evaluated and
   kept in a slot of its own */
void Lowering::variable_bound(Expression e, FunctionBuilder &b)
{
    Expression bound = e.operand();
    Value count = from_word(expression(bound, b), false, b);
    for (const VariableCount &held : variable_counts)
        if (held.bound == bound.index()) {
            b.store(held.count, count);
            return;
        }
    codegen::gen::Place kept{
        .address = b.slot(8, 8), .scalar = Scalar::I64, .align = 8};
    b.store(kept, count);
    variable_counts.append({.bound = bound.index(), .count = kept});
}

/* [ext:clang_vla]: the bytes of an object of `type`, its variable bounds as
   evaluated */
Value Lowering::object_bytes(Location at, Type type, FunctionBuilder &b)
{
    using codegen::gen::Binary;
    if (!type.is_variably_sized()) {
        if (auto layout = context.layout(type))
            return b.integer(vir::Type::I64,
                             static_cast<int64_t>(layout->size));
        refuse(at, "ext:clang_vla", "lowering the size of this type");
        return b.integer(vir::Type::I64, 0);
    }
    ArrayType array = *type.as_array();
    Value element = object_bytes(at, array.element(), b);
    if (!array.is_variable())
        return b.binary(
            Binary::Mul, element,
            b.integer(vir::Type::I64, static_cast<int64_t>(array.bound())),
            false, false);
    for (const VariableCount &held : variable_counts)
        if (held.bound == array.variable_bound())
            return b.binary(Binary::Mul, b.load(held.count), element, false,
                            false);
    refuse(at, "ext:clang_vla",
           "the size of a variably modified type not evaluated in this "
           "function");
    return b.integer(vir::Type::I64, 0);
}

/* [ext:clang_vla]: a local array of a run-time bound, the bytes taken from
   the stack (as the old vir-build's variable_array: a stack_save before the
   block's first), its elements constructed */
void Lowering::variable_length_array(Variable v, FunctionBuilder &b)
{
    using codegen::gen::Binary;
    Type element = v.type().element_type();
    auto layout = context.layout(element);
    if (!layout) {
        refuse(v.where(), "ext:clang_vla",
               "lowering a variable length array of this element type");
        return;
    }
    /* ([ext:clang_vla]: the array ends with its block, or a jump past
       it) */
    live.append({.of = none_value, .at = b.stack_save()});
    Value bytes = object_bytes(v.where(), v.type(), b);
    uint32_t alignment = std::max(layout->alignment, asked_of(v).alignment);
    Value room = bytes;
    if (alignment > 16)
        room = b.binary(Binary::Add, bytes,
                        b.integer(vir::Type::I64, alignment), false, false);
    Value at;
    if (zeroed_first(v))
        at = zeroed_allocation(room, b);
    else
        at = b.stack_allocate(room);
    if (alignment > 16) {
        Value address = b.convert(at, Scalar::Ptr, Scalar::U64);
        Value below = b.binary(Binary::Sub, b.integer(vir::Type::I64, 0),
                               address, false, false);
        at = b.offset(at, b.binary(Binary::And, below,
                                   b.integer(vir::Type::I64, alignment - 1),
                                   false, false));
    }
    place_local(v, at);
    debug.variable(v, at, true, b);
    auto initializer = v.initializer();
    if (initializer || !trivially_default_constructible(v.type()))
        construct_elements(v.where(), v.type(), initializer, at, b);
    if (!trivially_destructible(v.type()))
        live.append({.of = v.type(), .at = at});
}

/* the value an object of `type` is initialized with: a reference's is
   the address of the glvalue it is bound to ([dcl.init.ref]/5), another's
   the prvalue */
Value Lowering::initial_value(Type type, Expression initializer,
                              FunctionBuilder &b)
{
    if (type.as_reference())
        return address(initializer, b);
    return expression(initializer, b);
}

/* [expr.context]/2: a discarded-value expression: its effects, the calls
   in it wherever they are (`*g();` calls g; a non-volatile glvalue is not
   read) */
void Lowering::discarded(Expression e, FunctionBuilder &b)
{
    if (port::stack_guard_low()) {
        refuse(e.where(), "implimits",
               "lowering an expression nested deeper than the stack allows");
        return;
    }
    /* (evaluated already: a conditional's common operand) */
    if (common && common->operand == e)
        return;
    switch (e.kind()) {
    case ExpressionKind::Call:
    case ExpressionKind::MemberCall:
    case ExpressionKind::IndirectCall: {
        /* [class.temporary]/2: a class prvalue's result object */
        if (!e.is_prvalue() || trivially_destructible(e.type())) {
            call(e, b);
            return;
        }
        Value object = temporary(e.type(), b);
        initialize_object(e, object, false, b);
        live.append({.of = e.type(), .at = object});
        return;
    }
    /* (a volatile object is read: the analysis converted it for that,
       [expr.context]/2) */
    case ExpressionKind::LvalueToRvalue:
        if (e.operand().type().is_volatile()) {
            (void)expression(e, b);
            return;
        }
        discarded(e.operand(), b);
        return;
    case ExpressionKind::Indirection:
        /* (its index is checked all the same) */
        if (checks_bounds && e.is_array_element())
            (void)address(e, b);
        else
            discarded(e.operand(), b);
        return;
    case ExpressionKind::Conversion:
    case ExpressionKind::AddressOf:
    case ExpressionKind::Unary:
    case ExpressionKind::Materialize:
    case ExpressionKind::BitCast:
    case ExpressionKind::ArrayElement:
    case ExpressionKind::Forwarded:
        discarded(e.operand(), b);
        return;
    case ExpressionKind::Elementwise:
        elementwise(e, b);
        return;
    case ExpressionKind::BracedList:
    case ExpressionKind::Designated:
        VBUG("a braced-init-list not given to an object lowered");
    /* [class.temporary]/2: a temporary the constructor or the elements
       initialize */
    case ExpressionKind::Construct:
    case ExpressionKind::ValueInitialize:
    case ExpressionKind::Aggregate:
    case ExpressionKind::Constant:
    case ExpressionKind::StatementExpression: {
        /* ([expr.const]/13: of an immediate invocation's object only the
           destruction is left to do) */
        if (e.kind() == ExpressionKind::Constant &&
            (!e.is_prvalue() || trivially_destructible(e.type())))
            return;
        if (e.kind() == ExpressionKind::StatementExpression &&
            !e.type().as_class()) {
            statement(e.body(), b);
            return;
        }
        Value object = temporary(e.type(), b);
        initialize_object(e, object, false, b);
        /* [class.temporary]/4: destroyed as the last step of the
           full-expression (after a comma's right operand,
           [expr.comma]/1): the statement's end_full_expression */
        if (!trivially_destructible(e.type()))
            live.append({.of = e.type(), .at = object});
        return;
    }
    /* (and [expr.comma]/1: the left operand, then the right) */
    case ExpressionKind::Binary:
        if (e.right_first()) {
            discarded(e.right(), b);
            discarded(e.left(), b);
            return;
        }
        [[fallthrough]];
    case ExpressionKind::Comma:
    case ExpressionKind::MemberPointerAccess:
    case ExpressionKind::VectorElement:
        discarded(e.left(), b);
        discarded(e.right(), b);
        return;
    case ExpressionKind::Await:
        discarded(await(e, b), b);
        return;
    case ExpressionKind::Logical:
        (void)logical(e, b);
        return;
    case ExpressionKind::VectorOperation:
        for (Expression operand : e.arguments())
            discarded(operand, b);
        return;
    case ExpressionKind::Conditional:
        discarded_conditional(e, b);
        return;
    /* [expr.ref]/1: "The postfix expression before the dot or arrow is
       evaluated" */
    case ExpressionKind::Member:
        discarded(e.object(), b);
        return;
    case ExpressionKind::Assignment:
        (void)assign(e, b);
        return;
    case ExpressionKind::New:
        (void)new_expression(e, b);
        return;
    case ExpressionKind::Delete:
        delete_expression(e, b);
        return;
    case ExpressionKind::Destroy:
        destructor_call(e, b);
        return;
    case ExpressionKind::Throw:
        throw_expression(e, b);
        return;
    case ExpressionKind::TypeId:
        (void)type_information(e, b);
        return;
    case ExpressionKind::DynamicCast:
        (void)dynamic_cast_value(e, b);
        return;
    case ExpressionKind::BlockLiteral:
        (void)unextended(e, b);
        return;
    case ExpressionKind::TemplateParameterValue:
    case ExpressionKind::Lambda:
    case ExpressionKind::Dependent:
    case ExpressionKind::UnresolvedName:
    case ExpressionKind::Property:
    case ExpressionKind::DependentMember:
    case ExpressionKind::DependentScopeName:
    case ExpressionKind::VariableTemplateId:
    case ExpressionKind::OverloadSet:
    case ExpressionKind::Requires:
    case ExpressionKind::Requirement:
        VBUG("a template's dependent expression lowered");
    case ExpressionKind::PostIncrement:
        (void)assign(e.operand(), b);
        return;
    case ExpressionKind::VariableBound:
        variable_bound(e, b);
        return;
    /* [impl.clang]: a variable defined only where it is used, a static
       data member of a specialization or a constant, is emitted for being
       named, though nothing of it is read */
    case ExpressionKind::Name:
        if (auto variable = e.named().as_variable();
            variable && !variable->binding()) {
            variable_named(*variable);
            /* ([basic.start.dynamic]/7: initialized before the thread's first
               odr-use, which naming it is) */
            (void)thread_object(*variable, b);
        }
        /* ([basic.def.odr]/10: an odr-use, as [impl.clang] has it) */
        if (auto function = e.named().as_function())
            back_end.named(function_symbol(*function));
        return;
    case ExpressionKind::MemberAddress:
        if (auto function = e.declaration()->as_function();
            function && !function->is_virtual())
            back_end.named(function_symbol(*function));
        return;
    case ExpressionKind::VariableSize:
    case ExpressionKind::Literal:
    case ExpressionKind::StringLiteral:
    case ExpressionKind::This:
    case ExpressionKind::Caught:
    case ExpressionKind::Assigned:
    case ExpressionKind::TypeTrait:
    case ExpressionKind::Noexcept:
    case ExpressionKind::ConstantProbe:
    case ExpressionKind::Enumerator:
    case ExpressionKind::SizeOf:
    case ExpressionKind::OffsetOf:
    case ExpressionKind::LabelAddress:
        return;
    }
}

/* [impl.clang]: Microsoft's __va_start(&list, ...), of whose arguments only
   the first is evaluated */
Value Lowering::microsoft_list_start(Expression e, FunctionBuilder &b)
{
    if (!e.argument_count() || !lowered ||
        !lowered->definition_parameters().variadic())
        refuse(e.where(), "cstdarg.syn",
               "__va_start outside a function with an ellipsis");
    else
        b.start_list(expression(e.argument(0), b));
    return b.integer(vir::Type::I32, 0);
}

/* [ext:gnu_library_builtins] memcpy of a small constant size is the copy:
   no call, so no address of a local leaves the function */
Optional<Value> Lowering::library_copy(Expression e, FunctionBuilder &b)
{
    if (e.called().library_builtin() != BuiltinId::MemCpy ||
        e.argument_count() != 3)
        return none_value;
    Optional<int64_t> size = constant(e.argument(2));
    /* (x86-64: by eight registers) */
    int64_t limit = 64;
    if (back_end.target() == vir::Target::X8664linux && vectors.integer_bytes)
        limit = int64_t{8} * vectors.bytes;
    if (!size || *size < 0 || *size > limit)
        return none_value;
    Value to = expression(e.argument(0), b);
    Value from = expression(e.argument(1), b);
    auto bytes = static_cast<uint64_t>(*size);
    if (bytes < 64 || !VectorLowering(*this, b).copy_bytes(to, from, bytes))
        b.copy(to, 1, from, 1, bytes);
    return to;
}

/* [impl.clang] whether the virtual function `f` a call names is known to be
   the final overrider, at every level: `f` or the class of the object
   expression is final, or that names a variable or member, or is a prvalue.
   A program may see it: WebKit's operator delete destroys the object of a
   final class, and calls a function of it after that */
static bool is_known_overrider(Expression call, Function f)
{
    if (f.is_pure())
        return false;
    if (f.is_final())
        return true;
    Expression object = call.object_pointer();
    while (object.kind() == ExpressionKind::AddressOf ||
           (object.kind() == ExpressionKind::Conversion &&
            object.conversion() == ConversionKind::DerivedToBase))
        object = object.operand();
    auto of = object.type().as_class();
    if (auto pointer = object.type().as_pointer())
        of = pointer->pointee().as_class();
    if (!of)
        return false;
    bool known = of->is_final() || object.kind() == ExpressionKind::Materialize;
    if (auto destructor = of->destructor())
        known = known || destructor->is_final();
    if (object.kind() == ExpressionKind::Name)
        if (auto variable = object.named().as_variable())
            known = known || variable->type().as_class();
    if (object.kind() == ExpressionKind::Member)
        known = known || object.accessed_member().type().as_class();
    Class declared = *f.object_class();
    Class::BaseSubobjects place{.count = 1};
    if (Declaration(*of) != Declaration(declared))
        place = of->find_base(declared);
    if (!known || place.count != 1 || place.virtual_base)
        return false;
    VirtualMember last =
        final_overrider(*of, {.function = f,
                              .destructor = f.name().is_destructor(),
                              .slot = f.vtable_slot(),
                              .at = {.of = declared,
                                     .in = none_value,
                                     .within = place.first_offset}});
    return last.function && Declaration(*last.function) == Declaration(f);
}

/* [expr.call]/1: the address `e` calls: `named`'s, the final overrider's of a
   virtual one, or what the postfix-expression has; `object_pointer` is set
   from a pointer to member's object.  `complete`: a constructor's object is
   no base class subobject */
Value Lowering::callee_of(Expression e, Optional<Function> named, bool complete,
                          Optional<Value> &object_pointer, FunctionBuilder &b)
{
    if (named && named->is_virtual() &&
        e.kind() == ExpressionKind::MemberCall && !e.is_qualified_call() &&
        !is_known_overrider(e, *named)) {
        Value object = *object_pointer;
        Value callee = virtual_callee(*named, object, b);
        object_pointer = object;
        return callee;
    }
    if (named && e.kind() == ExpressionKind::Construct)
        return b.symbol_address(
            constructor_symbol(*named, complete).reference());
    if (named && named->name().is_destructor())
        return b.symbol_address(
            destructor_symbol(*named->object_class(), true).reference());
    if (named) {
        if (object_pointer && named->is_virtual() && context.microsoft_layout())
            object_pointer = b.offset(
                *object_pointer, given_past(*named->object_class(), named));
        return b.symbol_address(function_symbol(*named).reference());
    }
    if (e.callee().kind() != ExpressionKind::MemberPointerAccess)
        return expression(e.callee(), b);
    Value object{};
    Value callee = member_function_callee(e.callee(), object, b);
    object_pointer = object;
    return callee;
}

/* [expr.call]: a call of a function, named or through a pointer, whose
   parameters and result are scalars: the result's value, if it has one */
Value Lowering::call(Expression e, FunctionBuilder &b, Optional<Value> into,
                     Optional<BaseSubobject> base)

{
    Optional<Function> named;
    CallShape shape;
    /* (the calls made for the arguments are ordinary ones) */
    bool tail = std::exchange(pending_tail, false);
    if (tail && e.kind() == ExpressionKind::Call &&
        e.called().builtin() != BuiltinId::None) {
        refuse_tail(e.where(), "a musttail call of a builtin function");
        return b.integer(vir::Type::I32, 0);
    }
    if (e.kind() == ExpressionKind::Call &&
        e.called().builtin() != BuiltinId::None &&
        !*e.called().builtin_descriptor()->library)
        return builtin_call(e, b, into);
    if (e.kind() == ExpressionKind::Call) {
        if (auto made = header_instruction(e, b))
            return *made;
        if (e.called().library_builtin() == BuiltinId::VaStart)
            return microsoft_list_start(e, b);
        /* (an asm label, any declaration's, names a function of the
           program's) */
        if (e.called().library_builtin() == BuiltinId::Alloca &&
            !e.called().symbol_attributes().asm_label)
            return stack_space(
                e, from_word(expression(e.argument(0), b), false, b), b);
        if (!into)
            if (auto made = library_copy(e, b))
                return *made;
    }
    if (e.kind() != ExpressionKind::IndirectCall) {
        Function f = e.called();
        /* [expr.const]/13: an immediate invocation is a constant, not a
           call */
        if (f.constexpr_kind() == ConstexprKind::Consteval) {
            refuse(e.where(), "expr.const", "an immediate invocation");
            return b.integer(vir::Type::I32, 0);
        }
        named = f;
        check_inlined_features(f, e.where());
        shape.returns = f.return_type();
        shape.variadic = f.parameters().variadic();
        shape.returns_object = returns_object(f);
        if (e.kind() == ExpressionKind::Construct)
            shape.hidden = hidden_parameter(*f.object_class(), false, !base);
        shape.declare(f.parameters());
    } else {
        if (e.callee().type().as_block_pointer()) {
            refuse(e.where(), "ext:clang_blocks", "lowering a call of a block");
            return b.integer(vir::Type::I32, 0);
        }
        FunctionType f = e.callee_type();
        shape.returns = f.return_type();
        shape.variadic = f.is_variadic();
        for (Type parameter : f.parameter_types())
            shape.parameters.append({.type = parameter});
    }
    /* [abi:calls]: scalars, and objects of class type as the target
       classifies them, as the definition is */
    AbiSignature abi;
    bool through_member =
        e.kind() == ExpressionKind::IndirectCall &&
        e.callee().kind() == ExpressionKind::MemberPointerAccess;
    shape.member = e.kind() == ExpressionKind::MemberCall ||
                   e.kind() == ExpressionKind::Construct || through_member;
    /* [expr.call]/12: the arguments with no parameter, of the types the
       analysis promoted them to */
    uint32_t named_parameters = shape.parameters.size();
    uint32_t position = 0;
    for (Expression argument : e.arguments())
        if (position++ >= named_parameters)
            shape.parameters.append({.type = argument.type(), .unnamed = true});
    /* [impl.clang]: Microsoft's _setjmp(buffer) is told its caller's frame
       too, which longjmp unwinds to */
    bool sets_jump = named && named->library_builtin() == BuiltinId::Setjmp &&
                     named_parameters == 1;
    if (sets_jump)
        shape.parameters.append({.type = shape.parameters[0].type});
    abi_signature(shape, abi);
    if (abi.described != Described::Whole) {
        refuse(e.where(), "abi:calls", "lowering a call of this signature");
        return no_value(e.type(), b);
    }
    bool has_result = abi.has_result;
    Passed &result = abi.result;
    /* [expr.call]/7: "The postfix-expression is sequenced before each
       expression in the expression-list" */
    /* [class.this]/1: a member function's object pointer, `this`, comes
       before the parameters ([abi:calls]: an sret pointer is apart from
       them, SPEC-vir.md 9.2) */
    Optional<Value> object_pointer;
    /* [over.match.oper]/2: an assignment written as an operator evaluates
       its right operand, the last argument, first ([expr.ass]/1) */
    OwnedArray<Value> right;
    uint32_t mark = live.size();
    uint32_t last = e.arguments().size();
    if (e.right_first() && last) {
        last--;
        pass_parameter(e.argument(last), shape, last, abi, right, b);
    }
    if (e.kind() == ExpressionKind::MemberCall)
        object_pointer = expression(e.object_pointer(), b);
    /* (clang reports the calls left after optimization) */
    if (named && asked_of(*named).asks(SymbolRequest::CallDiagnosed)) {
        refuse(e.where(), "ext:gnu_attributes",
               "a call of a function declared with 'error' or 'warning' "
               "attribute");
        return b.integer(vir::Type::Ptr, 0);
    }
    Value callee = callee_of(e, named, !base, object_pointer, b);
    /* [class.ctor]/2: a constructor's object is the one the prvalue
       initializes */
    if (e.kind() == ExpressionKind::Construct)
        object_pointer = *into;
    /* [stmt.return]: a result of class type is made in `into` or a
       temporary, whose address an sret result is passed first
       (SPEC-vir.md 9.2) */
    OwnedArray<Value> arguments;
    Value destination{};
    if (has_result && result.aggregate) {
        destination = into.value_or(Value{});
        if (!into)
            destination = temporary(shape.returns, b);
        if (result.passing.kind == Passing::Kind::Result &&
            !abi.result_is_parameter)
            arguments.append(destination);
    }
    if (object_pointer)
        arguments.append(b.to_piece(*object_pointer, Scalar::Ptr));
    if (abi.result_is_parameter)
        arguments.append(b.to_piece(destination, Scalar::Ptr));
    using Hidden = CallShape::Hidden;
    bool hidden_last = shape.hidden == Hidden::MostDerived && !shape.variadic;
    if (shape.hidden != Hidden::None && !hidden_last)
        arguments.append(hidden_argument(shape.hidden, base, b));
    /* [expr.call]/8: "the initialization and destruction of each parameter
       occurs within the context of the calling function" (their order is
       unspecified: left to right here); a parameter of class type is a
       temporary the argument initializes, passed by its pieces or its
       address */
    position = 0;
    for (Expression argument : e.arguments()) {
        if (position == last)
            break;
        pass_parameter(argument, shape, position++, abi, arguments, b);
    }
    for (Value piece : right)
        arguments.append(piece);
    if (hidden_last)
        arguments.append(hidden_argument(shape.hidden, base, b));
    if (sets_jump)
        arguments.append(b.to_piece(b.jump_frame(), Scalar::Ptr));
    hand_over(mark, b);
    /* [except.spec]/6.1: the function called, or the pointer's type */
    bool may_throw = true;
    if (named)
        may_throw = !non_throwing(*named);
    else
        may_throw = !e.callee_type().is_noexcept();
    if (tail) {
        if (const char *why = no_tail_call(e, !may_throw, abi, shape.variadic);
            *why) {
            refuse_tail(e.where(), why);
            return b.integer(vir::Type::I32, 0);
        }
        b.unwind_to({});
        b.musttail_next();
    } else {
        before_call(may_throw, b);
        /* (one that does not throw returns null instead) */
        if (e.is_omissible_allocation() && (may_throw || !has_result))
            b.allocation_next();
    }
    if (has_result && result.aggregate) {
        std::array<Value, 4> pieces{};
        if (abi.result_is_parameter)
            (void)b.call(callee, abi.signature, arguments.data(),
                         arguments.size(), Scalar::Ptr, true);
        else
            b.call(callee, abi.signature, arguments.data(), arguments.size(),
                   &result.passing, pieces.data());
        b.unwind_to({});
        if (result.passing.kind == Passing::Kind::Registers)
            b.store_pieces(result.passing, destination,
                           context.layout(shape.returns)->alignment,
                           pieces.data());
        return destination;
    }
    Scalar result_scalar = Scalar::I32;
    if (has_result)
        result_scalar = result.scalar;
    Value value = b.call(callee, abi.signature, arguments.data(),
                         arguments.size(), result_scalar, has_result);
    b.unwind_to({});
    /* [dcl.attr.noreturn]/2: what follows is not reached, and not made */
    if (named && named->is_noreturn()) {
        b.trap();
        return no_value(e.type(), b);
    }
    if (!has_result)
        return b.integer(vir::Type::I32, 0);
    return b.from_piece(value, result_scalar);
}

bool Lowering::destroyed_by_callee(Type type) const
{
    return context.destroyed_by_callee(type);
}

void Lowering::hand_over(uint32_t mark, FunctionBuilder &b)
{
    bool left = false;
    for (uint32_t i = mark; i < live.size(); i++) {
        if (!live[i].argument || live[i].kind != LiveObject::Kind::Object)
            continue;
        /* (the jumps out of the arguments, which destroy them) */
        if (!left)
            leave_by_gotos(mark, b);
        left = true;
        retire(i);
    }
}

void Lowering::pass_parameter(Expression argument, const CallShape &shape,
                              uint32_t at, const AbiSignature &abi,
                              OwnedArray<Value> &arguments, FunctionBuilder &b)
{
    const CallShape::Taken &taken = shape.parameters[at];
    pass_argument(argument, taken.type, abi.groups[abi.places[at]].passed,
                  arguments, b);
    if (taken.object_size)
        arguments.append(b.to_piece(
            object_size_argument(argument, taken.object_size, b), Scalar::U64));
}

/* the object an argument is made in: one whose address is passed may have to
   be aligned past its type (Windows x64's vectors under 16 bytes) */
Value Lowering::argument_object(Type type, const Passed &p, FunctionBuilder &b)
{
    const ObjectLayout layout = *context.layout(type);
    uint32_t alignment = layout.alignment;
    if (p.passing.kind == Passing::Kind::Memory)
        alignment = std::max<uint32_t>(alignment, p.passing.align);
    return block_slot(layout.size, alignment, type, b);
}

/* [expr.call]/7: a parameter of type `type` initialized with `argument`: its
   value, or the pieces or the address of an object made for it */
void Lowering::pass_argument(Expression argument, Type type, const Passed &p,
                             OwnedArray<Value> &arguments, FunctionBuilder &b)
{
    if (!p.aggregate) {
        Value value = initial_value(type, argument, b);
        if (p.as_integer && p.scalar == Scalar::F32)
            value = b.bitcast(value, vir::Type::I32);
        else if (p.as_integer)
            value = b.bitcast(value, vir::Type::I64);
        arguments.append(b.to_piece(value, piece_scalar(p)));
        return;
    }
    if (argument.kind() == ExpressionKind::Forwarded) {
        forward_argument(argument, type, p, arguments, b);
        return;
    }
    Value object = argument_object(type, p, b);
    initialize_object(argument, object, false, b);
    /* [abi:non-trivial-parameters]: destroyed by the caller, at the end of
       the full-expression */
    if (destroyed_by_callee(type))
        live.append({.of = type,
                     .at = object,
                     .unwinding_only = true,
                     .argument = true});
    else if (p.by_address && !trivially_destructible(type))
        live.append({.of = type, .at = object, .parameter = true});
    if (p.by_address)
        object = b.to_piece(object, Scalar::Ptr);
    append_pieces(object, type, p, arguments, b);
}

/* the argument in the object at `object`: passed whole, or in registers */
void Lowering::append_pieces(Value object, Type type, const Passed &p,
                             OwnedArray<Value> &arguments, FunctionBuilder &b)
{
    if (p.passing.kind != Passing::Kind::Registers) {
        arguments.append(object);
        return;
    }
    std::array<Value, 4> pieces{};
    b.load_pieces(p.passing, object, context.layout(type)->alignment,
                  pieces.data());
    for (uint32_t k = 0; k < p.passing.pieces; k++)
        arguments.append(pieces[k]);
}

/* [class.inhctor.init]/1, [expr.prim.lambda.closure]/7: the parameter's
   own object passed on: by address the caller of this function destroys
   it, but where the callee of this call does (destroyed_by_callee) */
void Lowering::forward_argument(Expression argument, Type type, const Passed &p,
                                OwnedArray<Value> &arguments,
                                FunctionBuilder &b)
{
    Value object = address(argument.operand(), b);
    if (destroyed_by_callee(type))
        for (uint32_t i = 0; i < live.size(); i++)
            if (live[i].at.id == object.id &&
                live[i].kind == LiveObject::Kind::Object)
                retire(i);
    if (p.by_address) {
        arguments.append(b.to_piece(object, Scalar::Ptr));
        return;
    }
    if (const ObjectLayout layout = *context.layout(type);
        p.passing.kind == Passing::Kind::Memory &&
        p.passing.align > layout.alignment) {
        Value copy = argument_object(type, p, b);
        b.copy(copy, p.passing.align, object, layout.alignment, layout.size);
        object = copy;
    }
    append_pieces(object, type, p, arguments, b);
}

/* [basic.link]: a function's symbol, made at its first use: defined in
   this translation unit, or another's */
/* HACK: whether asked_of finds any, before it copies a record for each level */
static bool anything_asked(Declaration entity)
{
    if (entity.kept_attributes())
        return true;
    if (auto pattern = entity.instantiated_from(); pattern && anything_asked(*pattern))
        return true;
    if (auto f = entity.as_function())
        if (auto made = f->specialization())
            if (auto pattern = made->of().pattern())
                return anything_asked(*pattern);
    return false;
}

SymbolAttributes Lowering::asked_of(Declaration entity) const
{
    if (!anything_asked(entity))
        return {};
    SymbolAttributes asked;
    if (auto pattern = entity.instantiated_from())
        asked = asked_of(*pattern);
    /* (a member template of a class template's specialization has a pattern
       that is instantiated itself) */
    if (auto f = entity.as_function())
        if (auto made = f->specialization())
            if (auto pattern = made->of().pattern())
                asked.merge(asked_of(*pattern));
    if (auto kept = entity.kept_attributes())
        asked.merge(*kept);
    return asked;
}

void Lowering::give_visibility(Symbol made, SymbolVisibility v)
{
    if (v == SymbolVisibility::Hidden)
        back_end.visibility(made, "hidden");
    if (v == SymbolVisibility::Protected)
        back_end.visibility(made, "protected");
    if (v == SymbolVisibility::Default)
        back_end.visibility(made, "default");
}

/* a function's or a variable's; another unit's is hidden by an attribute, its
   own or a template argument's, never by what -fvisibility= says */
void Lowering::entity_visibility(Symbol made, Declaration entity,
                                 const SymbolAttributes &asked)
{
    auto f = entity.as_function();
    if (entity.is_defined() && !(f && inlined_from_elsewhere(*f))) {
        give_visibility(made, visibilities.of_entity(entity, asked));
        return;
    }
    SymbolVisibilities elsewhere(context, SymbolVisibility::Default, false);
    give_visibility(made, elsewhere.of_entity(entity, asked));
}

/* a type's type_info, a class's virtual tables */
void Lowering::type_symbol_visibility(Symbol made, Type type)
{
    if (!visibilities.all_default())
        give_visibility(made, visibilities.of_type(type));
}

/* ... another unit's: -fvisibility= says nothing of it */
void Lowering::declared_type_visibility(Symbol declared, Type type)
{
    if (visibilities.all_default())
        return;
    SymbolVisibilities elsewhere(context, SymbolVisibility::Default, false);
    give_visibility(declared, elsewhere.of_type(type));
}

/* the visibility and weakness of another symbol of the function (none: a member of `c` that no
   declaration makes): a complete constructor, a destructor's variant or a
   thunk */
void Lowering::variant_attributes(Symbol made, Optional<Function> f, Class c)
{
    /* ([ext:gnu_attributes]: each symbol of a weak one is) */
    if (f && asked_of(*f).weak)
        back_end.weak(made);
    if (!f || asks_inlining(*f))
        back_end.inline_written(made);
    if (visibilities.all_default() || has_local_symbol(c))
        return;
    if (f)
        entity_visibility(made, *f, asked_of(*f));
    else
        give_visibility(made, visibilities.of_implicit_member(c));
}

/* an attribute's string; none: null */
std::string_view Lowering::spelled(Optional<Name> name) const
{
    if (!name)
        return {};
    size_t length = 0;
    const char *text = context.spelling(*name, &length);
    return {text, length};
}

/* what code is made for `made`, and where: a coroutine's parts are as it is */
void Lowering::code_attributes(const SymbolAttributes &asked, Symbol made)
{
    size_t length = 0;
    if (asked.section) {
        const char *name = context.spelling(*asked.section, &length);
        back_end.section(made, name, length);
    }
    if (asked.target) {
        const char *features = context.spelling(*asked.target, &length);
        back_end.target_features(made, features, length);
    }
}

/* whether a parameter of f is an object its caller makes and destroys */
static bool has_parameter_of_caller(Function f)
{
    for (Parameter parameter : f.parameters())
        if (auto c = parameter.type.as_class())
            if (c->is_nontrivial_for_calls().value_or(true))
                return true;
    return false;
}

/* [dcl.inline]: a call of f is better inlined than made: f is written `inline`, or nobody wrote it (an implicitly
   declared member) or wrote it as a function (a lambda-expression).  Clang's inlinehint */
bool Lowering::asks_inlining(Function f) const
{
    auto of = f.object_class();
    return asked_of(f).inline_written || f.is_implicit() ||
           (of && of->is_closure());
}

/* AAPCS64 6.1.3: a function of an SVE value is of another procedure call
   standard */
static bool has_scalable_value(Function f)
{
    if (f.return_type().is_scalable())
        return true;
    for (Parameter parameter : f.parameters())
        if (parameter.type.is_scalable())
            return true;
    return false;
}

void Lowering::symbol_attributes(Declaration entity, Symbol made)
{
    if (auto f = entity.as_function(); f && has_scalable_value(*f))
        back_end.variant_pcs(made);
    SymbolAttributes asked = asked_of(entity);
    /* (more than the back end is given with the type) */
    if (auto v = entity.as_variable(); v && v->is_defined()) {
        Optional<Symbol> within;
        if (v->scope().is_block())
            within = building;
        debug.object(made, *v, within);
    }
    if (auto v = entity.as_variable())
        if (auto aligned = v->object_alignment(context);
            aligned && *aligned > context.layout(v->type())->alignment)
            back_end.align(made, static_cast<uint32_t>(*aligned));
    if (entity.as_function() && asked.alignment)
        back_end.align(made, asked.alignment);
    if (!visibilities.all_default() && !has_local_symbol(entity))
        entity_visibility(made, entity, asked);
    if (asked.asks_nothing())
        return;
    if (asked.asm_label) {
        size_t length = 0;
        const char *given = context.spelling(*asked.asm_label, &length);
        back_end.assembler_name(made, {given, length});
    }
    if (asked.weak || (asked.weak_import && !entity.is_defined()))
        back_end.weak(made);
    if (asked.selectany && entity.is_defined())
        back_end.selectany(made);
    if (context.is_imported(entity))
        back_end.imported(made);
    if (asked.used && entity.is_defined())
        back_end.keep(made);
    /* ([abi:non-trivial-parameters]: such a parameter is the caller's object,
       which the function may change.  By Microsoft's ABI the object a class is
       returned in may be a parameter too (AbiSignature::result_is_parameter),
       which nothing tells from another in VIR) */
    if (auto f = entity.as_function();
        f && (has_parameter_of_caller(*f) ||
              (context.microsoft_layout() && f->return_type().as_class()))) {
        asked.pure = false;
        asked.const_ = false;
    }
    back_end.requests(made, asked);
    auto variable = entity.as_variable();
    if (asked.asks(SymbolRequest::Retain) && variable &&
        variable->is_thread_local())
        refuse(entity.where(), "ext:gnu_attributes",
               "a thread_local variable the linker retains");
    if (asked.tls_model != ThreadModel::Unsaid)
        back_end.thread_model(made, asked.tls_model);
    code_attributes(asked, made);
    if (context.is_wasm() &&
        (asked.import_module || asked.import_name || asked.export_name))
        back_end.wasm_names(made, spelled(asked.import_module),
                            spelled(asked.import_name),
                            spelled(asked.export_name));
    if (asked.always_inline)
        back_end.always_inline(made);
    if (auto f = entity.as_function(); f && asks_inlining(*f))
        back_end.inline_written(made);
    if (entity.is_defined() && (asked.before_main || asked.after_main))
        back_end.run_at(made, asked.before_main, asked.after_main,
                        asked.priority);
}

void Lowering::explicit_instantiation(Function f)
{
    if (symbols[f.index()] || !f.body())
        return;
    OwnedBuffer name;
    SymbolName mangler(context, name.get());
    mangler.symbol(f);
    bool local = unit_local(f, mangler);
    /* [temp.explicit]/2, [abi:vague]: an explicit instantiation's
       definition is weak; [temp.expl.spec]: an explicit specialization's
       is this unit's alone, unless declared inline */
    Symbol made;
    if (f.explicitly() == Explicitly::Specialized &&
        (f.is_inline() || f.constexpr_kind() != ConstexprKind::None))
        made = back_end.inline_function(name.data(), name.size(), local);
    else if (f.explicitly() == Explicitly::Specialized || local)
        made = back_end.defined_function(name.data(), name.size(), local);
    else
        made =
            back_end.explicitly_instantiated_function(name.data(), name.size());
    symbols[f.index()] = made;
    back_end.preserve(made, f.parameters().declared().convention);
    symbol_attributes(f, made);
    inline_used.append(f);
}

/* an entity of this unit alone, itself or by what its name says (an argument
   of a specialization around it) */
bool Lowering::unit_local(Declaration entity, const SymbolName &name)
{
    return name.unit_local() || has_local_symbol(entity);
}

/* [ext:gnu_attributes]: overloads that differ in their enable_if conditions
   alone have one name by Microsoft's ABI */
void Lowering::refuse_condition_alone(Function f, const OwnedBuffer &name)
{
    if (f.parameters().declared().conditions)
        conditions_used = true;
    if (!conditions_used)
        return;
    for (Declaration d : f.scope()) {
        auto other = d.as_function();
        if (!other || *other == f || !(other->name() == f.name()) ||
            !symbols[other->index()])
            continue;
        OwnedBuffer its;
        SymbolName mangler(context, its.get());
        mangler.symbol(*other);
        if (its.size() == name.size() &&
            !memcmp(its.data(), name.data(), name.size())) {
            refuse(f.where(), "ext:gnu_attributes",
                   "overloads with one name by Microsoft's ABI");
            return;
        }
    }
}

Symbol Lowering::function_symbol(Function f)
{
    if (registry) {
        /* (append-only: what is published is read without the lock) */
        const uint32_t told = std::atomic_ref(registry->published[f.index().hashed()]).load(std::memory_order_acquire);
        if (told)
            return *registry->symbols[f.index()];
        if (!f.builtin_descriptor() && !context.microsoft_layout()) {
            OwnedBuffer name;
            SymbolName mangler(context, name.get());
            mangler.symbol(f);
            const bool local = unit_local(f, mangler);
            HackLock hack;
            if (auto made = registry->symbols[f.index()])
                return *made;
            return registry->function_symbol(f, name, local);
        }
        HackLock hack;
        return registry->function_symbol(f);
    }
    if (auto made = symbols[f.index()])
        return *made;
    /* a builtin of the C library's is a call of its function */
    if (auto builtin = f.builtin_descriptor();
        builtin && !f.symbol_attributes().asm_label) {
        const char *library = builtin->library;
        /* ([impl.clang]: Microsoft's library has these two inline, in
           <math.h>, and a long double there is a double) */
        if (context.microsoft_layout() && !strcmp(library, "ceill"))
            library = "ceil";
        else if (context.microsoft_layout() && !strcmp(library, "floorl"))
            library = "floor";
        Symbol made = back_end.library_function(library);
        symbols[f.index()] = made;
        return made;
    }
    OwnedBuffer name;
    SymbolName mangler(context, name.get());
    mangler.symbol(f);
    if (context.microsoft_layout())
        refuse_condition_alone(f, name);
    return function_symbol(f, name, unit_local(f, mangler));
}

Symbol Lowering::function_symbol(Function f, const OwnedBuffer &name, bool local)
{
    bool emitted = false;
    Symbol made = variant_symbol(f, local, name, emitted);
    back_end.preserve(made, f.parameters().declared().convention);
    /* ([impl.clang]: one gnu_inline and always_inline has a body for the
       calls here, its symbol another unit's) */
    bool copied = (inlined_alone(f) && f.body() && asked_of(f).always_inline) ||
                  inlined_from_elsewhere(f);
    symbols[f.index()] = made;
    symbol_attributes(f, made);
    if (!emitted)
        note_signature(f, made);
    if (copied || (emitted && made_where_used(f)))
        inline_used.append(f);
    if (hack_threaded) {
        std::atomic_ref(published[f.index().hashed()]).store(made.reference() + 1, std::memory_order_release);
        std::atomic_ref(hack_ready).store(inline_used.size(), std::memory_order_release);
    }
    return made;
}

void Lowering::note_signature(Function f, Symbol made, bool variant)
{
    if (!vir::target_is_wasm(back_end.target()))
        return;
    Optional<Class> of = f.object_class();
    bool destructor = f.name().is_destructor();
    CallShape shape{.returns = f.return_type(),
                    .member = of.has_value(),
                    .returns_object = returns_object(f),
                    .variadic = f.parameters().variadic()};
    /* (f's own symbol is the base object one's; a variant is the complete
       object's, told nothing more) */
    if ((f.is_constructor() || destructor) && !variant)
        shape.hidden = hidden_parameter(*of, destructor, false);
    shape.declare(f.parameters());
    AbiSignature abi;
    abi_signature(shape, abi);
    if (abi.described == Described::Whole) {
        back_end.signature_note(made, abi.signature);
        return;
    }
    /* ([impl.clang]: a class it takes or returns is not complete, so nothing
       here calls it; the linker looks at the type of a called function only,
       and the address is of the definition) */
    codegen::gen::Signature none;
    back_end.signature_note(made, none);
}

/* a complete or deleting destructor's: the object, which a complete one
   returns */
void Lowering::note_destructor_signature(Symbol made, bool deleting)
{
    if (!vir::target_is_wasm(back_end.target()))
        return;
    AbiSignature abi;
    abi_signature(
        {.member = true,
         .returns_object = !deleting && structor_returns_object(true)},
        abi);
    back_end.signature_note(made, abi.signature);
}

/* [class.mfct]/1: a member function defined in its class is inline, emitted
   where it is used ([dcl.inline]/6); [abi:vague]: an implicit
   instantiation likewise, in each unit that uses it; an explicit
   instantiation declaration's is another unit's, not instantiated here
   ([temp.explicit]/11) */
Symbol Lowering::variant_symbol(Optional<Function> f, bool local,
                                const OwnedBuffer &name, bool &emitted)
{
    /* ([ext:gnu_attributes]: an always_inline one is made where it is used
       too, [temp.explicit]/12: an inline function's instantiation is not
       suppressed, and no unit need define it) */
    if (f && hack_split(f->index().hashed())) {
        emitted = !hack_foreign(f->index().hashed());
        if (!emitted)
            return back_end.declared_function(name.data(), name.size());
        return back_end.defined_function(name.data(), name.size(), false);
    }
    emitted =
        !f || (f->body() && !inlined_alone(*f) && !context.is_imported(*f) &&
               (made_where_used(*f) || !context.is_other_units(*f)) &&
               (f->explicitly() != Explicitly::InstantiatedElsewhere ||
                asked_of(*f).always_inline));
    if (!emitted)
        return back_end.declared_function(name.data(), name.size());
    bool instantiated = f && f->explicitly() == Explicitly::Instantiated;
    if (!f ||
        (!instantiated && made_where_used(*f) && !f->has_internal_linkage()))
        return back_end.inline_function(name.data(), name.size(), local);
    if (instantiated && !local)
        return back_end.explicitly_instantiated_function(name.data(),
                                                         name.size());
    return back_end.defined_function(name.data(), name.size(),
                                     local || f->has_internal_linkage());
}

/* [abi:mangling-special-ctor-dtor]: whether a complete object of a class
   without virtual bases is made or destroyed by the C1 or D1 symbol.  Where
   the body is made where it is used, C1 is an alias this unit does not need
   ([impl.clang]); another unit need export no C2 (a library's may be C1
   alone).  Microsoft's ABI has one symbol for both */
bool Lowering::complete_variant_elsewhere(Function f)
{
    if (context.microsoft_layout() ||
        (f.is_defaulted() && !f.is_defaulted_later()))
        return false;
    /* (another unit's instantiation, but for an always_inline one, whose
       body is made here) */
    if (f.explicitly() == Explicitly::InstantiatedElsewhere)
        return !asked_of(f).always_inline;
    return !f.body() || !made_where_used(f);
}

Symbol Lowering::constructor_symbol(Function f, bool complete)
{
    bool virtual_bases = f.object_class()->has_virtual_bases();
    if (!complete || context.microsoft_layout() ||
        (!virtual_bases && !complete_variant_elsewhere(f)))
        return function_symbol(f);
    return complete_constructor(f);
}

/* the C1 symbol of `f`, made once: a call's and the definition's */
Symbol Lowering::complete_constructor(Function f)
{
    if (registry) {
        HackLock hack;
        return registry->complete_constructor(f);
    }
    for (const CompleteStructor &made : complete_structors)
        if (made.function == f)
            return made.symbol;
    OwnedBuffer name;
    SymbolName mangler(context, name.get());
    mangler.structor_symbol(f, StructorSymbol::Complete);
    bool emitted = false;
    Symbol symbol = variant_symbol(f, unit_local(f, mangler), name, emitted);
    back_end.preserve(symbol, f.parameters().declared().convention);
    variant_attributes(symbol, f, *f.object_class());
    /* (without virtual bases the definition makes C1 itself, but not
       another unit's) */
    complete_structors.append(
        {.function = f,
         .symbol = symbol,
         .emitted = (emitted && f.object_class()->has_virtual_bases()) ||
                    inlined_from_elsewhere(f)});
    return symbol;
}

/* a prvalue's value: an int's, or a pointer's */
Value Lowering::expression(Expression e, FunctionBuilder &b)
{
    Value made = unextended(e, b);
    /* (a wide one is the address of an object, extended where made) */
    if (e.is_prvalue() && !is_wide(e.type()) && padded_width(e.type()))
        return extended(e.type(), made, b);
    return made;
}

Value Lowering::unextended(Expression e, FunctionBuilder &b)
{
    if (port::stack_guard_low()) {
        refuse(e.where(), "implimits",
               "lowering an expression nested deeper than the stack allows");
        return no_value(e.type(), b);
    }
    /* (an assignment's right operand, emitted before its object; one kept
       in float is made a value below) */
    if (assignment && assignment->operand == e && !assignment->right_float)
        return assignment->right;
    if (common && common->operand == e)
        return common->value;
    /* (a pointer to member function's value is its object's address) */
    if (points_to_member_function(e.type()) && held_in_memory(e.type())) {
        if (!context.layout(e.type())) {
            refuse(e.where(), "expr.mptr.oper",
                   "a pointer to member function of a class with virtual bases "
                   "by Microsoft's ABI");
            return no_value(e.type(), b);
        }
        Value object = temporary(e.type(), b);
        member_function_pointer(e, object, b);
        return object;
    }
    /* (a __int128's value is the address of an object holding it) */
    if (is_wide(e.type()) || e.type().as_vector() || e.type().as_complex() ||
        e.type().is_scalable()) {
        if (assignment && assignment->old_left &&
            e.kind() == ExpressionKind::Assigned)
            return *assignment->old_left;
        Value object = temporary(e.type(), b);
        initialize_object(e, object, false, b);
        return object;
    }
    if (auto known = constant(e)) {
        objects_named(e);
        if (auto scalar = scalar_of(e.type()))
            return constant_value(*scalar, *known, b);
        refuse(e.where(), "basic.fundamental", "a value of this type");
        return b.integer(vir::Type::I32, 0);
    }
    switch (e.kind()) {
    case ExpressionKind::Call:
    case ExpressionKind::MemberCall:
    case ExpressionKind::IndirectCall:
        return call(e, b);
    case ExpressionKind::LvalueToRvalue:
        return loaded(e, b);
    case ExpressionKind::Conversion:
        return converted(e, b);
    /* [expr.unary.op]/3: the operand's address */
    case ExpressionKind::AddressOf:
        return address(e.operand(), b);
    case ExpressionKind::BitCast:
        return bit_cast(e, b);
    case ExpressionKind::Binary:
        return binary(e, b);
    case ExpressionKind::Unary:
        return unary(e, b);
    case ExpressionKind::Logical:
        return logical(e, b);
    case ExpressionKind::VectorOperation:
        return VectorLowering(*this, b).scalar(e);
    /* [expr.post.incr]/1: "The value computation of the ++ expression is
       sequenced before the modification of the operand object" */
    case ExpressionKind::TemplateParameterValue:
    case ExpressionKind::Lambda:
    case ExpressionKind::Dependent:
    case ExpressionKind::UnresolvedName:
    case ExpressionKind::Property:
    case ExpressionKind::DependentMember:
    case ExpressionKind::DependentScopeName:
    case ExpressionKind::VariableTemplateId:
    case ExpressionKind::OverloadSet:
    case ExpressionKind::Requires:
    case ExpressionKind::Requirement:
        VBUG("a template's dependent expression lowered");
    case ExpressionKind::New:
        return new_expression(e, b);
    case ExpressionKind::DynamicCast:
        return dynamic_cast_value(e, b);
    /* (void prvalues: evaluated for their effects) */
    case ExpressionKind::Delete:
    case ExpressionKind::Destroy:
    case ExpressionKind::Throw:
        discarded(e, b);
        return b.integer(vir::Type::I32, 0);
    case ExpressionKind::PostIncrement:
        (void)assign(e.operand(), b);
        return last_old_left.value_or(Value{});
    case ExpressionKind::Conditional:
        return conditional(e, Chosen::Value, b);
    case ExpressionKind::Comma:
        discarded(e.left(), b);
        return expression(e.right(), b);
    case ExpressionKind::Await:
        return expression(await(e, b), b);
    case ExpressionKind::VariableSize:
        return to_word(object_bytes(e.where(), e.measured_type(), b), b);
    case ExpressionKind::VariableBound:
        variable_bound(e, b);
        return Value{};
    /* [class.this]/1: the object pointer the function was called with */
    case ExpressionKind::This:
        return *this_value;
    /* [meta.const.eval]: false where the value is computed at run time
       (every other trait is a constant) */
    case ExpressionKind::TypeTrait:
        if (e.trait() == TypeTraitKind::IsConstantEvaluated)
            return constant_value(Scalar::Bool, 0, b);
        break;
    /* [expr.const]/13: (an arithmetic one is folded above) */
    case ExpressionKind::Constant:
        return address_value(e.constant().low, e.where(), b);
    case ExpressionKind::StatementExpression:
        return statement_expression(e, b);
    /* [ext:clang_blocks]: its object is the Blocks runtime's */
    case ExpressionKind::BlockLiteral:
        refuse(e.where(), "ext:clang_blocks", "lowering a block literal");
        break;
    case ExpressionKind::LabelAddress:
        return b.symbol_address(label_symbol(e.label(), e.where()).reference());
    /* [expr.ass]/6: E1's value, read once by its assignment */
    case ExpressionKind::Assigned:
        if (e.coroutine_value().kind != CoroutineValue::Kind::None)
            return coroutine_value(e, b);
        if (assignment && assignment->old_left)
            return *assignment->old_left;
        break;
    case ExpressionKind::TypeId:
    case ExpressionKind::Caught:
    case ExpressionKind::Literal:
    case ExpressionKind::StringLiteral:
    case ExpressionKind::Name:
    /* (a constant: above) */
    case ExpressionKind::MemberAddress:
    case ExpressionKind::MemberPointerAccess:
    case ExpressionKind::Materialize:
    case ExpressionKind::Construct:
    case ExpressionKind::ValueInitialize:
    case ExpressionKind::Aggregate:
    case ExpressionKind::BracedList:
    case ExpressionKind::Designated:
    case ExpressionKind::Indirection:
    case ExpressionKind::Member:
    case ExpressionKind::VectorElement:
    case ExpressionKind::Assignment:
    case ExpressionKind::Noexcept:
    case ExpressionKind::ConstantProbe:
    case ExpressionKind::Enumerator:
    case ExpressionKind::SizeOf:
    case ExpressionKind::OffsetOf:
    case ExpressionKind::ArrayElement:
    case ExpressionKind::Elementwise:
    case ExpressionKind::Forwarded:
        break;
    }
    return not_lowered(e, b);
}

Value Lowering::not_lowered(Expression e, FunctionBuilder &b)
{
    refuse(e.where(), "expr", "lowering this prvalue");
    return no_value(e.type(), b);
}

/* [conv.lval]/3.4: "the object indicated by the glvalue is read" */
Value Lowering::loaded(Expression e, FunctionBuilder &b)
{
    Optional<Scalar> scalar = scalar_of(e.type());
    if (!scalar) {
        refuse(e.where(), "conv.lval", "reading an object of this type");
        return no_value(e.type(), b);
    }
    /* [basic.def.odr]/4: o.v, v a static data member usable in constant
       expressions, needs no object v */
    Expression named = e.operand();
    while (named.kind() == ExpressionKind::Comma)
        named = named.right();
    if (named != e.operand() && named.kind() == ExpressionKind::Name)
        if (auto variable = named.named().as_variable();
            variable && !variable->type().as_reference())
            if (auto known = modelled_value(e, folding.evaluate_read(named))) {
                /* (the objects before v, not v's own name) */
                for (Expression part = e.operand();
                     part.kind() == ExpressionKind::Comma; part = part.right())
                    discarded(part.left(), b);
                if (*scalar == Scalar::Ptr)
                    return address_value(static_cast<uint64_t>(*known),
                                         e.where(), b);
                return constant_value(*scalar, *known, b);
            }
    /* a constexpr variable's value needs no object */
    Expression object = e.operand();
    while (object.kind() == ExpressionKind::Conversion &&
           object.conversion() == ConversionKind::Identity)
        object = object.operand();
    if (object.kind() == ExpressionKind::Name) {
        auto variable = object.named().as_variable();
        if (variable && variable->constant_state() == ConstantState::Constant &&
            variable->is_constexpr() && !variable->type().as_reference() &&
            !is_held_in_object(e.type().atomic_value().representation())) {
            if (*scalar == Scalar::Ptr)
                return address_value(variable->constant_value(), e.where(), b);
            return constant_value(
                *scalar, held_value(e.type(), variable->constant_value()), b);
        }
    }
    return read(e.operand(), *scalar, b);
}

/* [conv]: the value of a conversion whose result is a scalar */
Value Lowering::converted(Expression e, FunctionBuilder &b)
{
    switch (e.conversion()) {
    /* [conv.ptr]/1: "the null pointer value of that type" */
    case ConversionKind::NullPointer:
        /* (the operand's effects: a call returning std::nullptr_t) */
        if (e.operand().kind() != ExpressionKind::Literal)
            discarded(e.operand(), b);
        if (e.type().as_member_pointer())
            return constant_value(data_member_scalar(), zero_value(e.type()),
                                  b);
        return b.integer(vir::Type::Ptr, 0);
    /* [conv.qual], [conv.ptr]/2: the same address */
    case ConversionKind::Qualification:
    case ConversionKind::Identity:
    case ConversionKind::FunctionPointer:
    case ConversionKind::PointerToVoid:
    case ConversionKind::Pointer:
    case ConversionKind::PointerFromVoid:
    /* [ext:clang_atomic]: an atomic value is its T's */
    case ConversionKind::ToAtomic:
        return expression(e.operand(), b);
    /* [expr.reinterpret.cast]/4, /5: the address's 64 bits, an integer
       of fewer extended by its own sign first */
    case ConversionKind::IntegralToPointer:
    case ConversionKind::PointerToIntegral:
        return pointer_integer(e, b);
    /* [conv.array]/1: "a pointer to the first element"; [conv.func]/1:
       "a pointer to the function": the glvalue's address */
    case ConversionKind::ArrayToPointer:
        return array_address(e, b);
    case ConversionKind::BackingArray:
    case ConversionKind::FunctionToPointer:
        return address(e.operand(), b);
    case ConversionKind::IntegralPromotion:
    case ConversionKind::Integral:
    case ConversionKind::Boolean:
    case ConversionKind::FloatingPromotion:
    case ConversionKind::FloatingConversion:
    case ConversionKind::FloatingIntegral:
    /* [ext:gnu_complex]: (a complex result is made by
       initialize_object) */
    case ConversionKind::ComplexPromotion:
    case ConversionKind::ComplexConversion:
    case ConversionKind::RealToComplex:
    case ConversionKind::ComplexToReal:
        return arithmetic_conversion(e, b);
    /* (a void value is only discarded: lowered by discarded();
       DerivedToDirectBase is of a glvalue alone) */
    case ConversionKind::ToVoid:
    case ConversionKind::DerivedToDirectBase:
        break;
    case ConversionKind::DerivedToBase:
    case ConversionKind::BaseToDerived:
        return class_pointer(e, b);
    case ConversionKind::MemberOfBase:
    case ConversionKind::MemberOfDerived:
        return converted_data_member(e, b);
    /* [ext:gnu_vector_size]: a vector's bytes as an integer (a vector
       is made by initialize_object) */
    case ConversionKind::VectorBits:
        if (auto scalar = scalar_of(e.type()))
            return VectorLowering(*this, b).bits(e.operand(), *scalar);
        break;
    case ConversionKind::VectorSplat:
        break;
    }
    return not_lowered(e, b);
}

/* in place of a value nothing makes: of the register type its use asks for */
Value Lowering::no_value(Type type, FunctionBuilder &b)
{
    if (auto scalar = scalar_of(type))
        return constant_value(*scalar, 0, b);
    if (type.is_void())
        return b.integer(vir::Type::I32, 0);
    return b.integer(vir::Type::Ptr, 0);
}

/* [impl.clang]: an operand of constant value decides without code, the left
   one of any, the right one of what is only tested */
Value Lowering::logical(Expression e, FunctionBuilder &b, bool only_tested)
{
    /* a && b && c && ... groups to the left, as deep as it is long: a loop,
       from the innermost operation out, not a recursion */
    ScratchFrame<PendingLogical> outer(context.scratch);
    Expression first = e.left();
    while (first.kind() == ExpressionKind::Logical)
        first = first.left();
    /* (the operand evaluated first has no known value: nor has an operation
       of the chain, each of which would be evaluated down to it) */
    bool undecided = !decided(first);
    while (e.left().kind() == ExpressionKind::Logical &&
           (undecided || !decided(e.left()))) {
        if (!only_tested || !leaves_right_out(e))
            outer.append({.operation = e, .result = logical_result(b)});
        e = e.left();
        only_tested = true;
    }
    Value made = innermost_logical(e, b, only_tested);
    for (uint32_t i = outer.size(); i-- > 0;)
        made = logical_joined(outer[i], made, b);
    return made;
}

/* where an operation keeps its value until its paths join */
codegen::gen::Place Lowering::logical_result(FunctionBuilder &b)
{
    return {.address = b.slot(1, 1), .scalar = Scalar::Bool, .align = 1};
}

/* the outcome of e, only tested, is its left operand's */
bool Lowering::leaves_right_out(Expression e)
{
    /* (a condition with a temporary is a full-expression with cleanups,
       which clang does not take apart) */
    uint32_t temporaries = conditions.materialized();
    auto known = decided(e.right());
    return known && (*known != 0) == e.is_logical_and() &&
           conditions.materialized() == temporaries;
}

Value Lowering::innermost_logical(Expression e, FunctionBuilder &b,
                                  bool only_tested)
{
    if (auto known = decided(e.left())) {
        if ((*known != 0) != e.is_logical_and())
            return b.integer(vir::Type::I32, static_cast<int64_t>(*known != 0));
        if (only_tested)
            return tested(e.right(), b);
        return expression(e.right(), b);
    }
    if (only_tested && leaves_right_out(e))
        return tested(e.left(), b);
    PendingLogical pending{.operation = e, .result = logical_result(b)};
    Value left = tested(e.left(), b);
    return logical_joined(pending, left, b);
}

/* the rest of an operation whose left operand is emitted */
Value Lowering::logical_joined(PendingLogical pending, Value left,
                               FunctionBuilder &b)
{
    using codegen::gen::Label;
    Expression e = pending.operation;
    codegen::gen::Place result = pending.result;
    Label right = b.label();
    Label otherwise = b.label();
    Label joined = b.label();
    if (e.is_logical_and())
        b.branch_if(left, right, otherwise);
    else
        b.branch_if(left, otherwise, right);
    b.place(right);
    uint32_t mark = live.size();
    b.store(result, expression(e.right(), b));
    (void)flag_conditional_temporaries(mark, b);
    b.branch(joined);
    b.place(otherwise);
    b.store(result, b.integer(vir::Type::I32,
                              static_cast<int64_t>(!e.is_logical_and())));
    clear_conditional_flags(mark, live.size(), b);
    b.branch(joined);
    b.place(joined);
    return b.load(result);
}

Value Lowering::read(Expression glvalue, Scalar scalar, FunctionBuilder &b)
{
    if (glvalue.type().as_atomic() ||
        (glvalue.kind() == ExpressionKind::Assignment &&
         glvalue.assigned_object().type().as_atomic()))
        return read_atomic(glvalue, scalar, b);
    if (auto field = designated_bit_field(glvalue))
        return bit_field_value(*field, address(glvalue, b),
                               glvalue.type().is_volatile(), b);
    if (glvalue.kind() == ExpressionKind::VectorElement &&
        is_bool_vector(*glvalue.left().type().as_vector()))
        return VectorLowering(*this, b).packed_lane(glvalue, scalar);
    /* [expr.cond]/4: a glvalue that designates a bit-field when the chosen
       operand does: each read on its own path */
    if (glvalue.kind() == ExpressionKind::Conditional)
        return conditional(glvalue, Chosen::Read, b);
    /* [intro.execution]/7: a volatile object's read is a side effect, kept
       as written */
    if (glvalue.kind() == ExpressionKind::Name)
        for (const LateConstant &late : late_constants)
            if (glvalue.named() == Declaration(late.of))
                return constant_value(scalar, late.value, b);
    Value at = accessed_address(glvalue, b);
    Value read = b.load({.address = at,
                         .scalar = scalar,
                         .align = access_alignment(glvalue, scalar),
                         .is_volatile = glvalue.type().is_volatile(),
                         .tag = alias_tag(glvalue)});
    if (padded_width(glvalue.type()))
        return extended(glvalue.type(), read, b);
    return read;
}

void Lowering::share_common(Expression conditional, FunctionBuilder &b)
{
    auto operand = conditional.common_operand();
    if (!operand)
        return;
    /* (lowering it may meet the same expression) */
    common = none_value;
    Value value;
    if (!operand->is_prvalue())
        value = address(*operand, b);
    else if (points_to_member_function(operand->type()) &&
             held_in_memory(operand->type())) {
        /* (two words, kept in a slot for both uses) */
        value = b.slot(2 * word_bytes(), word_bytes());
        member_function_pointer(*operand, value, b);
    } else
        value = expression(*operand, b);
    common = CommonState{.operand = *operand, .value = value};
}

Value Lowering::conditional(Expression e, Chosen what, FunctionBuilder &b)
{
    Restore<Optional<CommonState>> restore(common, common);
    share_common(e, b);
    if (auto chosen = chosen_operand(e)) {
        if (what == Chosen::Address)
            return address(*chosen, b);
        if (what == Chosen::Value)
            return expression(*chosen, b);
    }
    Optional<Scalar> scalar = Scalar::Ptr;
    if (what != Chosen::Address)
        scalar = scalar_of(e.type());
    if (!scalar) {
        refuse(e.where(), "expr.cond", "lowering a conditional of this type");
        return b.integer(vir::Type::I32, 0);
    }
    codegen::gen::Place result{
        .address = b.slot(scalar_bytes(*scalar), scalar_bytes(*scalar)),
        .scalar = *scalar,
        .align = scalar_bytes(*scalar)};
    ConditionalPaths paths = begin_conditional(e, b);
    for (bool first : {true, false}) {
        Expression operand = conditional_arm(e, paths, first, b);
        Value value;
        if (what == Chosen::Address &&
            operand.kind() == ExpressionKind::Member &&
            operand.accessed_member().bit_width())
            refuse(operand.where(), "expr.cond",
                   "lowering a conditional lvalue that is a bit-field");
        if (operand.type().is_void())
            discarded(operand, b);
        else if (what == Chosen::Address)
            value = address(operand, b);
        else if (what == Chosen::Read)
            value = read(operand, *scalar, b);
        else
            value = expression(operand, b);
        /* [expr.cond]/2.1: a throw-expression has no value */
        if (!b.is_terminated() && !operand.type().is_void())
            b.store(result, value);
        end_conditional_arm(paths, first, b);
    }
    return b.load(result);
}

/* [impl.clang]: of a conditional with a constant condition, the operand
   evaluated, at -O0 too: the other may name what nothing defines */
Optional<Expression> Lowering::chosen_operand(Expression e)
{
    auto condition = decided(e.condition());
    if (!condition)
        return none_value;
    if (*condition)
        return e.if_true();
    return e.if_false();
}

void Lowering::discarded_conditional(Expression e, FunctionBuilder &b)
{
    Restore<Optional<CommonState>> restore(common, common);
    share_common(e, b);
    if (auto chosen = chosen_operand(e)) {
        discarded(*chosen, b);
        return;
    }
    ConditionalPaths paths = begin_conditional(e, b);
    for (bool first : {true, false}) {
        discarded(conditional_arm(e, paths, first, b), b);
        end_conditional_arm(paths, first, b);
    }
}

/* [expr.cond]/6 of a class: the chosen operand initializes the object */
void Lowering::initialize_conditional(Expression e, Value at,
                                      FunctionBuilder &b,
                                      Optional<BaseSubobject> base,
                                      bool overlapping)
{
    Restore<Optional<CommonState>> restore(common, common);
    share_common(e, b);
    if (auto chosen = chosen_operand(e)) {
        initialize_object(*chosen, at, false, b, base, overlapping);
        return;
    }
    ConditionalPaths paths = begin_conditional(e, b);
    for (bool first : {true, false}) {
        Expression arm = conditional_arm(e, paths, first, b);
        /* [expr.cond]/2.1: a throw-expression initializes nothing */
        if (arm.type().is_void())
            discarded(arm, b);
        else
            initialize_object(arm, at, false, b, base, overlapping);
        end_conditional_arm(paths, first, b);
    }
}

/* [expr.cond]/1: the condition, then one of the two operands: the
   temporaries each makes are flagged, and the flags cleared on the other
   path (the first operand's once the second's are known) */
Lowering::ConditionalPaths Lowering::begin_conditional(Expression e,
                                                       FunctionBuilder &b)
{
    /* [impl.clang]: one of two constants is selected, not branched to: its
       condition is a value, evaluated in full */
    Value condition;
    if (e.is_prvalue() && constant(e.if_true()) && constant(e.if_false()))
        condition = expression(e.condition(), b);
    else
        condition = tested(e.condition(), b);
    ConditionalPaths paths{.if_true = b.label(),
                           .if_false = b.label(),
                           .first_end = b.label(),
                           .joined = b.label(),
                           .mark = live.size()};
    b.branch_if(condition, paths.if_true, paths.if_false);
    return paths;
}

Expression Lowering::conditional_arm(Expression e, ConditionalPaths &paths,
                                     bool first, FunctionBuilder &b)
{
    if (first) {
        b.place(paths.if_true);
        return e.if_true();
    }
    b.place(paths.if_false);
    paths.second_mark = live.size();
    clear_conditional_flags(paths.mark, paths.second_mark, b);
    return e.if_false();
}

void Lowering::end_conditional_arm(const ConditionalPaths &paths, bool first,
                                   FunctionBuilder &b)
{
    if (first) {
        (void)flag_conditional_temporaries(paths.mark, b);
        b.branch(paths.first_end);
        return;
    }
    (void)flag_conditional_temporaries(paths.second_mark, b);
    b.branch(paths.joined);
    b.place(paths.first_end);
    clear_conditional_flags(paths.second_mark, live.size(), b);
    b.branch(paths.joined);
    b.place(paths.joined);
}

/* [expr.unary.op]/7-/10: +, -, ! and ~ of the (promoted) operand's
   value */
Value Lowering::unary(Expression e, FunctionBuilder &b)
{
    using codegen::gen::Binary;
    /* [ext:gnu_complex]: __real__ or __imag__ of a complex prvalue */
    if (e.operand().type().as_complex()) {
        Optional<Scalar> part = scalar_of(e.type());
        Value at = ComplexLowering(*this, b).part_address(e);
        if (part)
            return b.load({.address = at,
                           .scalar = *part,
                           .align = scalar_bytes(*part),
                           .is_volatile = false});
    }
    Optional<Scalar> scalar = scalar_of(e.operand().type());
    if (!scalar) {
        refuse(e.where(), "expr.unary.op", "lowering an operator of this type");
        return b.integer(vir::Type::I32, 0);
    }
    Value value = expression(e.operand(), b);
    vir::Type type = codegen::gen::scalar_type(*scalar);
    switch (e.unary_operator()) {
    case UnaryOperator::Plus:
    case UnaryOperator::Real:
        return value;
    /* [ext:gnu_complex]: of a real value, evaluated */
    case UnaryOperator::Imag:
        if (codegen::gen::scalar_is_float(*scalar))
            return constant_value(*scalar, 0, b);
        return b.integer(type, 0);
    /* /8: "The negative of an unsigned quantity is computed by subtracting
       its value from 2^n" (a signed one's out of range is undefined) */
    case UnaryOperator::Minus: {
        /* (a floating-point value's: its sign flipped, -0.0 of 0.0) */
        if (codegen::gen::scalar_is_float(*scalar))
            return b.negate(value);
        bool is_signed = context.is_signed(e.type().representation());
        return b.binary(codegen::gen::Binary::Sub, b.integer(type, 0), value,
                        is_signed, is_signed);
    }
    case UnaryOperator::Complement:
        return b.binary(codegen::gen::Binary::Xor, value, b.integer(type, -1),
                        false, false);
    case UnaryOperator::Not:
        return b.compare(codegen::gen::Compare::Eq, value, b.integer(type, 0),
                         false);
    }
    return value;
}

/* [expr.mul] to [expr.or]: the operation on the operands' values, in
   their (common) type; a comparison's is 0 or 1 */
/* [expr.add]/4: a pointer plus or minus an integer J points J elements
   on; /5: two pointers' difference is the number of elements between
   them; [expr.rel], [expr.eq]: pointers compare as addresses */
/* [expr.spaceship]: -1, 0 or 1 of ordered operands: the operands once, then
   (left > right) - (left < right), which is 0 of equal ones; of
   floating-point operands that are neither, the unordered value */
Value Lowering::three_way(Expression e, FunctionBuilder &b)
{
    using codegen::gen::Binary;
    using codegen::gen::Compare;
    Type operands = e.left().type().unqualified();
    bool wide = is_wide(operands);
    if ((!wide && !scalar_of(operands)) || !scalar_of(e.type())) {
        refuse(e.where(), "expr", "lowering an operator of this type");
        return b.integer(vir::Type::I32, 0);
    }
    bool is_signed =
        !operands.as_pointer() && context.is_signed(operands.representation());
    Value left = expression(e.left(), b);
    Value right = expression(e.right(), b);
    Value greater;
    Value less;
    if (wide) {
        greater = wide_compare(Compare::Gt, left, right, operands, b);
        less = wide_compare(Compare::Lt, left, right, operands, b);
    } else {
        greater = b.compare(Compare::Gt, left, right, is_signed);
        less = b.compare(Compare::Lt, left, right, is_signed);
    }
    Value order = b.binary(Binary::Sub, greater, less, true, false);
    if (operands.is_floating_point()) {
        /* (0 of equal operands and of unordered ones: the unordered value
           times whether they are) */
        Value equal;
        if (wide)
            equal = wide_compare(Compare::Eq, left, right, operands, b);
        else
            equal = b.compare(Compare::Eq, left, right, is_signed);
        Value differ = b.binary(Binary::Or, greater, less, false, false);
        Value ordered = b.binary(Binary::Or, differ, equal, false, false);
        Value one = b.integer(vir::Type::I32, 1);
        Value unordered = b.binary(Binary::Xor, ordered, one, false, false);
        Value value = b.binary(Binary::Mul, unordered,
                               b.integer(vir::Type::I32, e.unordered_value()),
                               true, false);
        order = b.binary(Binary::Add, order, value, true, false);
    }
    return b.convert(order, Scalar::I32, *scalar_of(e.type()));
}

Value Lowering::pointer_binary(Expression e, Optional<Value> known_left,
                               FunctionBuilder &b)
{
    using codegen::gen::Binary;
    using codegen::gen::Compare;
    Value left = {};
    Value right = {};
    if (e.right_first())
        right = expression(e.right(), b);
    if (known_left)
        left = *known_left;
    else
        left = expression(e.left(), b);
    if (!e.right_first())
        right = expression(e.right(), b);
    BinaryOperator op = e.binary_operator();
    if (op != BinaryOperator::Add && op != BinaryOperator::Subtract) {
        Compare compare = Compare::Eq;
        switch (op) {
        case BinaryOperator::Less:
            compare = Compare::Lt;
            break;
        case BinaryOperator::Greater:
            compare = Compare::Gt;
            break;
        case BinaryOperator::LessEqual:
            compare = Compare::Le;
            break;
        case BinaryOperator::GreaterEqual:
            compare = Compare::Ge;
            break;
        case BinaryOperator::NotEqual:
            compare = Compare::Ne;
            break;
        default:
            break;
        }
        return b.compare(compare, left, right, false);
    }
    Type pointee = e.left().type().unqualified().as_pointer()->pointee();
    /* [ext:clang_vla]: a variably sized element's stride is known at run
       time */
    Value scale = object_bytes(e.where(), pointee, b);
    if (!e.right().type().as_pointer())
        right = from_word(
            right, context.is_signed(e.right().type().representation()), b);
    if (e.right().type().as_pointer()) {
        Value bytes = b.difference(left, right);
        /* [expr.add]/5.1: both point into one array */
        return to_word(b.exact_quotient(bytes, scale), b);
    }
    if (checks_bounds)
        check_bounds(e, right, b);
    Value bytes = b.binary(Binary::Mul, right, scale, true, true);
    if (op == BinaryOperator::Subtract)
        bytes = b.negate(bytes);
    return b.offset(left, bytes);
}

/* e's left operand is one more operation of its chain: an arithmetic one
   whose value is computed where it is used, and no constant */
bool Lowering::continues_chain(Expression e)
{
    Expression left = e.left();
    if (left.kind() != ExpressionKind::Binary || e.right_first() ||
        e.binary_operator() == BinaryOperator::ThreeWay)
        return false;
    if (e.right().type().as_complex())
        return false;
    if (is_wide(left.type()) || !scalar_of(left.type()) ||
        padded_width(left.type()))
        return false;
    if ((assignment && assignment->operand == left) ||
        (common && common->operand == left))
        return false;
    return !constant(left);
}

/* a + b + c + ... groups to the left, as deep as it is long: a loop, from
   the innermost operation out, not a recursion */
Value Lowering::binary(Expression e, FunctionBuilder &b)
{
    ScratchFrame<Expression> outer(context.scratch);
    while (continues_chain(e)) {
        outer.append(e);
        e = e.left();
    }
    Value made = binary(e, none_value, b);
    for (uint32_t i = outer.size(); i-- > 0;)
        made = binary(outer[i], made, b);
    return made;
}

/* the operation e, of the left operand's value when it is known */
Value Lowering::binary(Expression e, Optional<Value> known_left,
                       FunctionBuilder &b)
{
    using codegen::gen::Binary;
    using codegen::gen::Compare;
    if (e.binary_operator() == BinaryOperator::ThreeWay)
        return three_way(e, b);
    if (e.left().type().as_complex() || e.right().type().as_complex())
        return ComplexLowering(*this, b).compare(e);
    if (e.left().type().as_pointer() || e.right().type().as_pointer())
        return pointer_binary(e, known_left, b);
    if (e.left().type().as_member_pointer())
        return member_pointers_compared(e, b);
    Type operands = e.left().type().unqualified();
    bool wide = is_wide(operands);
    bool count_is_wide = is_wide(e.right().type());
    if ((!wide && !scalar_of(operands)) ||
        (!count_is_wide && !scalar_of(e.right().type())) ||
        !scalar_of(e.type())) {
        refuse(e.where(), "expr", "lowering an operator of this type");
        return b.integer(vir::Type::I32, 0);
    }
    bool is_signed = context.is_signed(operands.representation());
    Value left = {};
    if (known_left)
        left = *known_left;
    else
        left = expression(e.left(), b);
    Value right = expression(e.right(), b);
    /* (a wide shift count: its low word) */
    if (!wide && count_is_wide)
        right = wide_to_scalar(right, e.right().type(), Scalar::I32, b);
    struct Operation {
        bool compares;
        Binary binary;
        Compare compare;
    };
    static constexpr std::array operations = {
        Operation{.compares = false,
                  .binary = Binary::Mul,
                  .compare = Compare::Eq}, /* Multiply */
        Operation{.compares = false,
                  .binary = Binary::Div,
                  .compare = Compare::Eq}, /* Divide */
        Operation{.compares = false,
                  .binary = Binary::Rem,
                  .compare = Compare::Eq}, /* Remainder */
        Operation{.compares = false,
                  .binary = Binary::Add,
                  .compare = Compare::Eq}, /* Add */
        Operation{.compares = false,
                  .binary = Binary::Sub,
                  .compare = Compare::Eq}, /* Subtract */
        Operation{.compares = false,
                  .binary = Binary::Shl,
                  .compare = Compare::Eq}, /* ShiftLeft */
        Operation{.compares = false,
                  .binary = Binary::Shr,
                  .compare = Compare::Eq}, /* ShiftRight */
        Operation{.compares = true,
                  .binary = Binary::Add,
                  .compare = Compare::Lt}, /* Less */
        Operation{.compares = true,
                  .binary = Binary::Add,
                  .compare = Compare::Gt}, /* Greater */
        Operation{.compares = true,
                  .binary = Binary::Add,
                  .compare = Compare::Le}, /* LessEqual */
        Operation{.compares = true,
                  .binary = Binary::Add,
                  .compare = Compare::Ge}, /* GreaterEqual */
        Operation{.compares = true,
                  .binary = Binary::Add,
                  .compare = Compare::Eq}, /* Equal */
        Operation{.compares = true,
                  .binary = Binary::Add,
                  .compare = Compare::Ne}, /* NotEqual */
        Operation{.compares = false,
                  .binary = Binary::And,
                  .compare = Compare::Eq}, /* BitAnd */
        Operation{.compares = false,
                  .binary = Binary::Xor,
                  .compare = Compare::Eq}, /* BitXor */
        Operation{.compares = false,
                  .binary = Binary::Or,
                  .compare = Compare::Eq}, /* BitOr */
    };
    const Operation &o = operations[static_cast<size_t>(e.binary_operator())];
    if (o.compares && wide)
        return b.convert(wide_compare(o.compare, left, right, operands, b),
                         Scalar::I32, *scalar_of(e.type()));
    if (o.compares)
        return b.compare(o.compare, left, right, is_signed);
    /* a shift's right operand has its own type: the left one's width */
    if (o.binary == Binary::Shl || o.binary == Binary::Shr) {
        Scalar from = Scalar::I32;
        if (!count_is_wide)
            from = *scalar_of(e.right().type());
        right = b.convert(right, from, *scalar_of(operands));
    }
    /* [expr.pre]/4: a signed result out of its type's range is undefined
       (no signed wrap); a shift's is defined ([expr.shift]/2) */
    bool no_signed_wrap =
        is_signed && (o.binary == Binary::Add || o.binary == Binary::Sub ||
                      o.binary == Binary::Mul);
    return b.binary(o.binary, left, right, is_signed, no_signed_wrap);
}

/* [conv.prom], [conv.integral]: the operand's value extended or
   truncated to the destination's scalar; [conv.bool]/1: "A zero value,
   null pointer value, or null member pointer value is converted to
   false; any other value is converted to true" */
Value Lowering::arithmetic_conversion(Expression e, FunctionBuilder &b)
{
    if (e.operand().type().as_complex())
        return ComplexLowering(*this, b).converted(e);
    if (e.operand().type().as_member_pointer())
        return member_pointer_test(e.operand(), b);
    Optional<Scalar> from = scalar_of(e.operand().type());
    Optional<Scalar> to = scalar_of(e.type());
    if (is_wide(e.operand().type()) && to) {
        return wide_to_scalar(expression(e.operand(), b), e.operand().type(),
                              *to, b);
    }
    /* a constant of a type with no scalar (__int128) converted to one
       that has: its value */
    if (!from && to) {
        if (auto known = constant(e))
            return constant_value(*to, *known, b);
    }
    if (!from || !to) {
        refuse(e.where(), "conv", "lowering a conversion of this type");
        /* (a placeholder of the type its user expects) */
        if (to)
            return constant_value(*to, 0, b);
        return b.integer(vir::Type::I32, 0);
    }
    Value value = expression(e.operand(), b);
    if (e.conversion() == ConversionKind::Boolean) {
        Value zero = constant_value(*from, 0, b);
        return b.compare(codegen::gen::Compare::Ne, value, zero, false);
    }
    return b.convert(value, *from, *to);
}

/* [lex.string]/12: the string-literal's object: its code units and a '\0',
   each of the character type's size */
Symbol Lowering::string_symbol(Expression literal)
{
    StringUnits units = literal.string_units();
    auto size = static_cast<uint8_t>(
        context.layout(literal.type().as_array()->element())->size);
    OwnedArray<uint8_t> bytes;
    bytes.resize((static_cast<size_t>(units.count) + 1) * size);
    context.write_units(units, units.count, size, bytes.data());
    /* [lex.string]/12: "is appended to every string-literal" (resize()
       leaves what the memory held) */
    memset(bytes.data() + static_cast<size_t>(units.count) * size, 0, size);
    return back_end.string_literal(bytes.data(), units.count + 1, size);
}

/* [ext:gnu_attributes], [cpp.pragma]: what a packed class's member is
   known to be aligned to, at most the `wanted` its type asks for */
uint32_t Lowering::alignment_in(DataMember member, uint32_t wanted)
{
    uint64_t offset = member.offset();
    if (offset)
        wanted = static_cast<uint32_t>(
            std::min<uint64_t>(wanted, offset & (~offset + 1)));
    if (auto owner = member.scope().owner())
        if (auto of = owner->as_class()) {
            /* ([abi:class-types]: as a base class subobject it is placed by
               its alignment without its virtual bases) */
            uint32_t of_class = of->alignment();
            if (of->has_virtual_bases())
                of_class = std::min(of_class, of->nonvirtual_alignment());
            wanted = std::min(wanted, of_class);
        }
    return wanted;
}

/* a member object initialized as its type is laid out: with moves of
   vector registers that trap on an address less than 16 aligned */
void Lowering::aligned_object(DataMember member)
{
    auto layout = context.layout(member.type());
    if (layout && layout->alignment >= 16 &&
        alignment_in(member, layout->alignment) < 16)
        refuse(member.where(), "ext:gnu_attributes",
               "lowering the initialization of a packed member of this type");
}

/* the alignment of the object a glvalue designates, `wanted` unless it is
   a subobject of a packed class's object */
uint32_t Lowering::alignment_of(Expression e, uint32_t wanted) const
{
    /* [ext:microsoft_unaligned] */
    if (e.type().qualifiers().unaligned_)
        return 1;
    switch (e.kind()) {
    case ExpressionKind::Member:
        return std::min(alignment_in(e.accessed_member(), wanted),
                        alignment_of(e.object(), wanted));
    /* (a lane is as aligned as its size, if the vector is) */
    case ExpressionKind::VectorElement:
        return alignment_of(e.left(), wanted);
    case ExpressionKind::Assignment:
        return alignment_of(e.assigned_object(), wanted);
    case ExpressionKind::Comma:
        return alignment_of(e.right(), wanted);
    case ExpressionKind::Conversion:
        if (e.conversion() == ConversionKind::DerivedToBase ||
            e.conversion() == ConversionKind::ArrayToPointer)
            return alignment_of(e.operand(), wanted);
        /* (a cast to a pointer: its type may have been written with such a
           typedef-name, which the type itself does not remember) */
        return std::min(wanted, pointee_alignment(e, wanted));
    /* [expr.sub]/1: an element of an array member; *&member */
    case ExpressionKind::Indirection:
    case ExpressionKind::AddressOf:
        return alignment_of(e.operand(), wanted);
    case ExpressionKind::Binary:
        if (e.left().type().as_pointer())
            return alignment_of(e.left(), wanted);
        if (e.right().type().as_pointer())
            return alignment_of(e.right(), wanted);
        return wanted;
    default:
        return std::min(wanted, pointee_alignment(e, wanted));
    }
}

/* what an access of the scalar object `e` designates may take its address to
   be aligned to: a data member's may be more than its own type's, as its class
   is laid out (two halves of an aligned class are one store then, under
   -mstrict-align too) */
uint32_t Lowering::access_alignment(Expression e, Scalar scalar) const
{
    uint32_t wanted = scalar_bytes(scalar);
    if (e.kind() == ExpressionKind::Member &&
        !e.accessed_member().type().as_reference())
        wanted = std::max(wanted, 16u);
    return alignment_of(e, wanted);
}

/* [ext:gnu_attributes] aligned of a typedef-name (SymbolAttributes'
   alias_alignment): what a pointer or reference `e` designates is as
   aligned as its type unless it may be one to such a typedef-name's */
uint32_t Lowering::pointee_alignment(Expression e, uint32_t wanted) const
{
    /* (a pointer variable's value points where the variable does) */
    if (e.kind() == ExpressionKind::LvalueToRvalue && e.type().as_pointer() &&
        e.operand().kind() == ExpressionKind::Name)
        e = e.operand();
    Type type = e.type();
    if (auto pointer = type.as_pointer())
        type = pointer->pointee();
    if (type.qualifiers().unaligned_)
        return 1;
    uint32_t weakest = context.weakest_alignment(type, wanted);
    if (weakest == wanted)
        return weakest;
    const bool is_pointer_as_typed =
        e.type().as_pointer() && !context.pointer_carries_alignment(e.type());
    if (e.kind() == ExpressionKind::Conversion && e.is_explicit() &&
        is_pointer_as_typed)
        return wanted;
    if (e.kind() != ExpressionKind::Name)
        return weakest;
    auto variable = e.named().as_variable();
    /* (an object declared so is as aligned as its type) */
    if (!variable ||
        (!e.type().as_pointer() && !variable->type().as_reference()))
        return wanted;
    if (uint32_t asked = variable->symbol_attributes().alias_alignment)
        return asked;
    /* (a parameter's type is as written, but for a template's) */
    const bool is_parameter =
        variable->scope().kind() == ScopeKind::FunctionParameters;
    if (is_parameter && !parameters_as_written)
        return weakest;
    if (is_pointer_as_typed ||
        (is_parameter && variable->type().as_reference()))
        return wanted;
    return weakest;
}

/* [basic.lval]/1.1: a glvalue's object or function, as its address */
Value Lowering::address(Expression e, FunctionBuilder &b)
{
    if (common && common->operand == e)
        return common->value;
    if (extending && *extending == e) {
        Restore<Optional<Expression>> restore(extending, none_value);
        return extended_address(e, b);
    }
    switch (e.kind()) {
    case ExpressionKind::Name: {
        auto variable = e.named().as_variable();
        if (!variable) {
            Function function = *e.named().as_function();
            return b.symbol_address(function_symbol(function).reference());
        }
        /* [dcl.struct.bind]: the lvalue a structured binding refers to */
        if (auto bound = variable->binding())
            return address(*bound, b);
        /* [expr.const]/4: a reference with constant initialization names
           what it refers to, its own object unread */
        bool lasting =
            variable->is_constexpr() ||
            (!variable->is_thread_local() &&
             variable->storage_duration() == StorageDuration::Static);
        if (variable->type().as_reference() && lasting &&
            variable->constant_state() == ConstantState::Unknown)
            (void)constant_object(*variable);
        if (variable->type().as_reference() && lasting &&
            variable->constant_state() == ConstantState::Constant)
            return address_value(variable->constant_value(), e.where(), b);
        if (variable->is_thread_local())
            if (auto own = thread_object(*variable, b))
                return *own;
        Value at = variable_address(*variable, e.where(), b);
        /* [dcl.ref]: a reference's object holds the address of the one it
           refers to */
        if (variable->type().as_reference())
            return b.load({.address = at,
                           .scalar = Scalar::Ptr,
                           .align = scalar_bytes(Scalar::Ptr),
                           .tag = alias_tag(variable->type())});
        return at;
    }
    /* [lex.string]/13: an object of static storage duration */
    case ExpressionKind::StringLiteral:
        return b.symbol_address(string_symbol(e).reference());
    /* [expr.unary.op]/1: the object the pointer points to */
    case ExpressionKind::Indirection:
        return element_address(e, b);
    /* [expr.ref]/6.2: the member subobject, at its offset in the object
       ([abi:class-types]) */
    case ExpressionKind::Member: {
        Value object = accessed_address(e.object(), b);
        uint64_t offset = e.accessed_member().offset();
        Value at = object;
        if (offset)
            at = b.offset(object, static_cast<int64_t>(offset));
        /* [dcl.ref]: a reference member holds the address of the object
           it refers to */
        if (e.accessed_member().type().as_reference())
            return b.load({.address = at,
                           .scalar = Scalar::Ptr,
                           .align = alignment_of(e, scalar_bytes(Scalar::Ptr)),
                           .tag = alias_tag(e.accessed_member().type())});
        return at;
    }
    case ExpressionKind::VectorElement:
        return VectorLowering(*this, b).lane_address(e);
    case ExpressionKind::ArrayElement: {
        Value array = address(e.operand(), b);
        return b.offset(
            array,
            element_positions[element_positions.size() - 1 - e.element_loop()]);
    }
    case ExpressionKind::Forwarded:
        return address(e.operand(), b);
    case ExpressionKind::Elementwise:
        break;
    /* [expr.call]/14: a call of a function returning a reference is an
       lvalue: the address it returns */
    case ExpressionKind::Call:
    case ExpressionKind::MemberCall:
    case ExpressionKind::IndirectCall:
        return call(e, b);
    /* [expr.ass]/1: "their result is an lvalue referring to the left
       operand" */
    case ExpressionKind::Assignment:
        return assign(e, b);
    /* [class.derived]/2: a base class subobject, at its offset
       ([abi:class-types]) */
    case ExpressionKind::Conversion:
        if (e.conversion() == ConversionKind::DerivedToDirectBase)
            return direct_base_address(address(e.operand(), b),
                                       *e.operand().type().as_class(),
                                       *e.type().as_class(), b);
        if (e.conversion() == ConversionKind::DerivedToBase ||
            e.conversion() == ConversionKind::BaseToDerived) {
            Value object = address(e.operand(), b);
            if (e.conversion() == ConversionKind::DerivedToBase)
                return base_address(object, *e.operand().type().as_class(),
                                    *e.type().as_class(), b);
            int64_t offset = class_offset(*e.operand().type().as_class(),
                                          *e.type().as_class(), e.conversion());
            if (!offset)
                return object;
            return b.offset(object, offset);
        }
        return address(e.operand(), b);
    /* [conv.rval]: a temporary the prvalue initializes */
    case ExpressionKind::Materialize:
        return materialize(e, false, b);
    /* [expr.mptr.oper]/2 (of a member function, only called: call()) */
    case ExpressionKind::MemberPointerAccess:
        return member_through_pointer(e, b);
    case ExpressionKind::MemberAddress:
    case ExpressionKind::Constant:
        return address_value(e.constant().low, e.where(), b);
    case ExpressionKind::TypeId:
        return type_information(e, b);
    case ExpressionKind::DynamicCast:
        return dynamic_cast_value(e, b);
    /* [except.throw]/3 */
    case ExpressionKind::Caught:
        return *caught_object;
    /* ([expr.cond]/2.1: an operand of a conditional glvalue) */
    case ExpressionKind::Throw:
        discarded(e, b);
        return b.integer(vir::Type::Ptr, 0);
    case ExpressionKind::New:
    case ExpressionKind::Delete:
    case ExpressionKind::Destroy:
    case ExpressionKind::BracedList:
    case ExpressionKind::Designated:
    case ExpressionKind::BitCast:
    case ExpressionKind::This:
    case ExpressionKind::TypeTrait:
    case ExpressionKind::Noexcept:
    case ExpressionKind::ConstantProbe:
    case ExpressionKind::Enumerator:
    case ExpressionKind::SizeOf:
    case ExpressionKind::OffsetOf:
    case ExpressionKind::VariableBound:
    case ExpressionKind::VariableSize:
    case ExpressionKind::StatementExpression:
    case ExpressionKind::LabelAddress:
    case ExpressionKind::Literal:
    case ExpressionKind::LvalueToRvalue:
    case ExpressionKind::Construct:
    case ExpressionKind::ValueInitialize:
    case ExpressionKind::Aggregate:
    case ExpressionKind::AddressOf:
    case ExpressionKind::Binary:
    case ExpressionKind::VectorOperation:
    case ExpressionKind::Logical:
    case ExpressionKind::TemplateParameterValue:
    case ExpressionKind::Lambda:
    case ExpressionKind::BlockLiteral:
    case ExpressionKind::Dependent:
    case ExpressionKind::UnresolvedName:
    case ExpressionKind::Property:
    case ExpressionKind::DependentMember:
    case ExpressionKind::DependentScopeName:
    case ExpressionKind::VariableTemplateId:
    case ExpressionKind::OverloadSet:
    case ExpressionKind::Requires:
    case ExpressionKind::Requirement:
        VBUG("a template's dependent expression lowered");
    case ExpressionKind::PostIncrement:
        break;
    /* [expr.comma]/1: the right operand's object; [expr.cond]/7.1: the
       chosen operand's */
    /* [ext:gnu_complex]: the part __real__ or __imag__ names */
    case ExpressionKind::Unary:
        if (e.operand().type().as_complex())
            return ComplexLowering(*this, b).part_address(e);
        if (e.unary_operator() == UnaryOperator::Real)
            return address(e.operand(), b);
        break;
    case ExpressionKind::Comma:
        discarded(e.left(), b);
        return address(e.right(), b);
    case ExpressionKind::Assigned:
        if (e.coroutine_value().kind != CoroutineValue::Kind::None)
            return coroutine_value(e, b);
        break;
    case ExpressionKind::Await:
        return address(await(e, b), b);
    case ExpressionKind::Conditional:
        return conditional(e, Chosen::Address, b);
    }
    refuse(e.where(), "basic.lval", "lowering this glvalue");
    return b.integer(vir::Type::Ptr, 0);
}

/* [expr.ass]/2: the left operand's object given the right operand's
   value; /6: of E1 op= E2, E1 evaluated once (its address), and read for
   E1 op E2; the left operand's address */
Value Lowering::assign(Expression e, FunctionBuilder &b)
{
    Expression object = e.assigned_object();
    /* [impl.clang]: clang has no code for an assignment to a conditional of
       bit-fields, which a constant expression evaluates */
    if (designates_bit_field(object) && !designated_bit_field(object)) {
        Expression conditional = object;
        while (conditional.kind() != ExpressionKind::Conditional) {
            if (conditional.kind() == ExpressionKind::Comma)
                conditional = conditional.right();
            else
                conditional = conditional.assigned_object();
        }
        context.ill_formed(conditional.where(), "expr.cond",
                           "cannot compile this conditional operator yet");
        failed = true;
        return b.integer(vir::Type::Ptr, 0);
    }
    /* [class.copy.assign]/12: of a class, its trivial copy assignment,
       whose parameter is a reference ([class.copy.assign]/2): the right
       operand is evaluated first to the object the reference binds to,
       then the left; the bytes are read only by the copy after both (a
       left operand that changes the right object, as a call may, is
       seen) */
    if (object.type().as_class()) {
        ObjectLayout layout = *context.layout(object.type());
        /* (the analysis bound the parameter: the value is the glvalue,
           a materialized temporary of a prvalue among them) */
        Value right = address(e.assigned_value(), b);
        Value left = accessed_address(object, b);
        /* (it may be a base class subobject, whose tail padding may hold
           what comes after it, [abi:class-types]) */
        Class assigned = *object.type().as_class();
        uint64_t size = assigned.nonvirtual_size();
        /* [class.copy.assign]/12: the subobjects, not the virtual table
           pointer: the left object's dynamic type stays */
        if (assigned.is_polymorphic()) {
            uint32_t word = word_bytes();
            if (size > word)
                b.copy(b.offset(left, word), word, b.offset(right, word), word,
                       size - word);
            return left;
        }
        if (!assigned.is_empty()) {
            b.copy(left, alignment_of(object, layout.alignment), right,
                   alignment_of(e.assigned_value(), layout.alignment), size);
            return left;
        }
        /* (no byte to copy, but the objects are used) */
        for (Expression used : {e.assigned_value(), object})
            if (used.kind() == ExpressionKind::Name)
                discarded(used, b);
        return left;
    }
    /* [class.copy.assign]/12: an array member whose elements are assigned as
       their bytes */
    if (object.type().as_array()) {
        ObjectLayout layout = *context.layout(object.type());
        Value right = address(e.assigned_value(), b);
        Value left = address(object, b);
        b.copy(left, alignment_of(object, layout.alignment), right,
               alignment_of(e.assigned_value(), layout.alignment), layout.size);
        return left;
    }
    if (object.type().as_atomic()) {
        Value stored;
        return atomic_assign(e, stored, b);
    }
    if (object.type().as_vector())
        return assign_vector(e, b);
    if (object.type().as_complex())
        return assign_complex(e, b);
    if (object.type().is_scalable()) {
        Value right =
            scalable_operand(e.assigned_value(), names_variable(object), b);
        Value left = accessed_address(object, b);
        copy_scalable(object.type(), left, right, b);
        return left;
    }
    if (is_wide(object.type()))
        return assign_wide(e, b);
    /* (two words: the right operand's kept apart until the object is
       known, as a scalar's value is) */
    if (points_to_member_function(object.type()) &&
        held_in_memory(object.type())) {
        Value right = expression(e.assigned_operand(), b);
        Value left = accessed_address(object, b);
        Restore<Optional<AssignmentState>> active(
            assignment,
            AssignmentState{.operand = e.assigned_operand(), .right = right});
        member_function_pointer(e.assigned_value(), left, b);
        return left;
    }
    Optional<Scalar> scalar = scalar_of(object.type());
    if (!scalar) {
        refuse(e.where(), "expr.ass", "lowering an assignment of this type");
        return b.integer(vir::Type::Ptr, 0);
    }
    /* [class.bit]: a bit-field's unit is read, its bits replaced, and
       written (the same order of evaluation as below) */
    if (auto field = designated_bit_field(object)) {
        bool is_volatile = object.type().is_volatile();
        Value right = expression(e.assigned_operand(), b);
        Value unit = address(object, b);
        Optional<Value> old_left;
        if (e.compound_operator())
            old_left = bit_field_value(*field, unit, is_volatile, b);
        last_old_left = old_left;
        Restore<Optional<AssignmentState>> active(
            assignment, AssignmentState{.operand = e.assigned_operand(),
                                        .right = right,
                                        .old_left = old_left});
        Value value = expression(e.assigned_value(), b);
        store_bit_field(*field, unit, value, is_volatile, b);
        return unit;
    }
    /* [expr.ass]/1: "The right operand is sequenced before the left
       operand"; "the assignment is sequenced after the value computation
       of the right and left operands": the right operand's value, then
       the object, then of E1 op= E2 E1's value and the operation */
    Value right = expression(e.assigned_operand(), b);
    const codegen::gen::Place access = {
        .address = accessed_address(object, b),
        .scalar = *scalar,
        .align = access_alignment(object, *scalar),
        .is_volatile = object.type().is_volatile(),
        .tag = alias_tag(object)};
    Optional<Value> old_left;
    if (e.compound_operator())
        old_left = b.load(access);
    last_old_left = old_left;
    Restore<Optional<AssignmentState>> active(
        assignment, AssignmentState{.operand = e.assigned_operand(),
                                    .right = right,
                                    .old_left = old_left});
    Value value = expression(e.assigned_value(), b);
    b.store(access, value);
    return access.address;
}

/* the scalar of the most bytes, at most `left`, that one access reads */
static Scalar piece_of(uint32_t left)
{
    if (left >= 8)
        return Scalar::U64;
    if (left >= 4)
        return Scalar::U32;
    if (left >= 2)
        return Scalar::U16;
    return Scalar::U8;
}

/* bits as an integer of 64: the bytes that hold them, which may be nine at any
   address and no others, joined */
Value Lowering::bits_value(Value at, BitSpan bits, bool is_volatile,
                           FunctionBuilder &b)
{
    using codegen::gen::Binary;
    auto word = [&b](uint64_t value) {
        return b.integer(vir::Type::I64, static_cast<int64_t>(value));
    };
    uint32_t bytes = (bits.shift + bits.width + 7) / 8;
    Value joined = word(0);
    for (uint32_t from = 0; from < bytes;) {
        Scalar scalar = piece_of(bytes - from);
        Value piece = b.convert(b.load({.address = b.offset(at, from),
                                        .scalar = scalar,
                                        .align = 1,
                                        .is_volatile = is_volatile}),
                                scalar, Scalar::U64);
        if (from == 0 && bits.shift)
            piece =
                b.binary(Binary::Shr, piece, word(bits.shift), false, false);
        if (from)
            piece = b.binary(Binary::Shl, piece, word(from * 8 - bits.shift),
                             false, false);
        joined = b.binary(Binary::Or, joined, piece, false, false);
        from += scalar_bytes(scalar);
    }
    if (uint32_t above = 64 - bits.width) {
        joined = b.binary(Binary::Shl, joined, word(above), false, false);
        joined =
            b.binary(Binary::Shr, joined, word(above), bits.is_signed, false);
    }
    return joined;
}

/* [ext:gnu_attributes]: a packed bit-field's value, and its assignment */
Value Lowering::packed_bit_field_value(DataMember field, Value at,
                                       bool is_volatile, FunctionBuilder &b)
{
    bool is_signed = context.is_signed(field.type().representation());
    Value joined = bits_value(at,
                              {.shift = field.bit_shift(),
                               .width = field.bit_width(),
                               .is_signed = is_signed},
                              is_volatile, b);
    return b.convert(joined, Scalar::I64, *scalar_of(field.type()));
}

void Lowering::store_packed_bit_field(DataMember field, Value at, Value value,
                                      bool is_volatile, FunctionBuilder &b)
{
    store_bits(at, {.shift = field.bit_shift(), .width = field.bit_width()},
               b.convert(value, *scalar_of(field.type()), Scalar::U64),
               is_volatile, b);
}

void Lowering::store_bits(Value at, BitSpan bits, Value value, bool is_volatile,
                          FunctionBuilder &b)
{
    using codegen::gen::Binary;
    auto word = [&b](uint64_t number) {
        return b.integer(vir::Type::I64, static_cast<int64_t>(number));
    };
    uint32_t bytes = (bits.shift + bits.width + 7) / 8;
    uint64_t ones = ~uint64_t{0} >> (64 - bits.width);
    Value given = b.binary(Binary::And, value, word(ones), false, false);
    for (uint32_t from = 0; from < bytes;) {
        Scalar scalar = piece_of(bytes - from);
        uint64_t whole = ~uint64_t{0} >> (64 - scalar_bytes(scalar) * 8);
        uint64_t held = ones;
        Value piece = given;
        if (from == 0) {
            held <<= bits.shift;
            if (bits.shift)
                piece = b.binary(Binary::Shl, piece, word(bits.shift), false,
                                 false);
        } else {
            uint32_t below = from * 8 - bits.shift;
            held >>= below;
            piece = b.binary(Binary::Shr, piece, word(below), false, false);
        }
        held &= whole;
        const codegen::gen::Place access = {.address = b.offset(at, from),
                                            .scalar = scalar,
                                            .align = 1,
                                            .is_volatile = is_volatile};
        if (held != whole) {
            Value old = b.convert(b.load(access), scalar, Scalar::U64);
            old = b.binary(Binary::And, old, word(whole & ~held), false, false);
            piece = b.binary(Binary::And, piece, word(held), false, false);
            piece = b.binary(Binary::Or, piece, old, false, false);
        }
        b.store(access, b.convert(piece, Scalar::U64, scalar));
        from += scalar_bytes(scalar);
    }
}

/* [class.bit]: the bits of an integer of several words are read and written
   a word at a time, each in the pieces of the bytes that hold it */
void Lowering::load_wide_bit_field(DataMember field, Value at, bool is_volatile,
                                   Value out, FunctionBuilder &b)
{
    using codegen::gen::Binary;
    bool is_signed = context.is_signed(field.type().representation());
    uint64_t words = context.layout(field.type())->size / 8;
    Value above = b.integer(vir::Type::I64, 0);
    for (uint32_t k = 0; k < words; k++) {
        Value word = above;
        if (uint32_t from = k * 64; from < field.bit_width()) {
            uint32_t width = std::min(field.bit_width() - from, 64U);
            uint32_t first = field.bit_shift() + from;
            bool last = from + width == field.bit_width();
            word = bits_value(b.offset(at, first / 8),
                              {.shift = first % 8,
                               .width = width,
                               .is_signed = is_signed && last},
                              is_volatile, b);
            if (last && is_signed)
                above = b.binary(Binary::Shr, word,
                                 b.integer(vir::Type::I64, 63), true, false);
        }
        b.store({.address = b.offset(out, int64_t{k} * 8),
                 .scalar = Scalar::U64,
                 .align = 8},
                word);
    }
}

void Lowering::store_wide_bit_field(DataMember field, Value at, Value from,
                                    bool is_volatile, FunctionBuilder &b)
{
    for (uint32_t k = 0; k * 64 < field.bit_width(); k++) {
        uint32_t first = field.bit_shift() + k * 64;
        store_bits(b.offset(at, first / 8),
                   {.shift = first % 8,
                    .width = std::min(field.bit_width() - k * 64, 64U)},
                   wide_word(from, k, false, b), is_volatile, b);
    }
}

/* the unit of the class that `field` is accessed in */
BitFieldUnit Lowering::bit_field_unit(DataMember field)
{
    DeclarationIndex at = field.index();
    if (!at.precedes(bit_field_units.next()) ||
        !bit_field_units[at].access.bytes)
        divide_bit_fields(
            context, *field.scope().owner()->as_class(),
            {.unaligned_is_cheap = !back_end.aligns_accesses(),
             .volatile_containers = context.unnamed_bit_fields_align()},
            bit_field_units);
    return bit_field_units[at];
}

/* [intro.memory]/3: a bit-field in bytes no other memory location shares
   ("two or more threads of execution can access separate memory locations
   without interfering with each other"): a volatile one in its unit, any other
   in its own bytes if they are an aligned integer, else in the unit too;
   `unit`: its address, offset() in the class */
codegen::gen::Place Lowering::bit_field_place(DataMember field, Value unit,
                                              bool is_volatile,
                                              FunctionBuilder &b)
{
    uint64_t at = field.offset() * 8 + field.bit_shift();
    ByteRange range{.start = at / 8,
                    .bytes = (at % 8 + field.bit_width() + 7) / 8};
    if (is_volatile || !std::has_single_bit(range.bytes) ||
        range.start % range.bytes) {
        BitFieldUnit known = bit_field_unit(field);
        ByteRange whole = known.access;
        if (is_volatile)
            whole = known.volatile_access;
        /* (wider than a register: the field's own) */
        if (whole.bytes <= 8)
            range = whole;
    }
    uint32_t align = 1;
    Class c = *field.scope().owner()->as_class();
    if (!field.is_packed_bit_field() && std::has_single_bit(range.bytes) &&
        !(range.start % range.bytes) && c.alignment() >= range.bytes)
        align = static_cast<uint32_t>(range.bytes);
    int64_t from = static_cast<int64_t>(range.start) -
                   static_cast<int64_t>(field.offset());
    if (from)
        unit = b.offset(unit, from);
    return {.address = unit,
            .scalar = *scalar_of(field.type()),
            .align = align,
            .is_volatile = is_volatile,
            .shift = static_cast<uint8_t>(at - range.start * 8),
            .width = static_cast<uint8_t>(field.bit_width()),
            .unit = static_cast<uint8_t>(range.bytes)};
}

/* (a packed one's bits may be in nine bytes) */
static bool in_nine_bytes(DataMember field)
{
    return uint32_t{field.bit_shift()} % 8 + field.bit_width() > 64;
}

Value Lowering::bit_field_value(DataMember field, Value unit, bool is_volatile,
                                FunctionBuilder &b)
{
    if (in_nine_bytes(field))
        return packed_bit_field_value(field, unit, is_volatile, b);
    return b.load(bit_field_place(field, unit, is_volatile, b));
}

void Lowering::store_bit_field(DataMember field, Value unit, Value value,
                               bool is_volatile, FunctionBuilder &b)
{
    if (in_nine_bytes(field)) {
        store_packed_bit_field(field, unit, value, is_volatile, b);
        return;
    }
    b.store(bit_field_place(field, unit, is_volatile, b), value);
}

/* [conv.ptr]/3: "The null pointer value is converted to the null pointer
   value of the destination type"; another pointer to its base class
   subobject, at its offset (`this`, never null, needs no test) */
Value Lowering::class_pointer(Expression e, FunctionBuilder &b)
{
    Value pointer = expression(e.operand(), b);
    Class derived = *e.operand().type().as_pointer()->pointee().as_class();
    Class base = *e.type().as_pointer()->pointee().as_class();
    bool to_derived = e.conversion() == ConversionKind::BaseToDerived;
    int64_t offset = class_offset(derived, base, e.conversion());
    if (!offset && (to_derived || !derived.find_base(base).virtual_base))
        return pointer;
    bool never_null = e.operand().kind() == ExpressionKind::This;
    if (never_null && to_derived)
        return b.offset(pointer, offset);
    if (never_null)
        return base_address(pointer, derived, base, b);
    Value result = b.slot(8, 8);
    const codegen::gen::Place place = {.address = result,
                                       .scalar = Scalar::Ptr,
                                       .align = scalar_bytes(Scalar::Ptr)};
    b.store(place, pointer);
    codegen::gen::Label adjust = b.label();
    codegen::gen::Label done_ = b.label();
    b.branch_if(b.compare(codegen::gen::Compare::Ne, pointer,
                          b.integer(vir::Type::Ptr, 0), false),
                adjust, done_);
    b.place(adjust);
    if (to_derived)
        b.store(place, b.offset(pointer, offset));
    else
        b.store(place, base_address(pointer, derived, base, b));
    b.branch(done_);
    b.place(done_);
    return b.load(place);
}

/* what a conversion between the classes `from` and `to`, one the other's
   base, adds to the address */
int64_t Lowering::class_offset(Class from, Class to, ConversionKind conversion)
{
    if (conversion == ConversionKind::BaseToDerived)
        return -static_cast<int64_t>(to.find_base(from).first_offset);
    return static_cast<int64_t>(from.find_base(to).first_offset);
}

/* [expr.reinterpret.cast]/4, /5 */
Value Lowering::pointer_integer(Expression e, FunctionBuilder &b)
{
    Value value = expression(e.operand(), b);
    bool to_pointer = e.conversion() == ConversionKind::IntegralToPointer;
    Type integral = e.type();
    if (to_pointer)
        integral = e.operand().type();
    Optional<Scalar> scalar = scalar_of(integral);
    if (!scalar) {
        refuse(e.where(), "conv", "lowering a conversion of this type");
        return b.integer(vir::Type::Ptr, 0);
    }
    if (!to_pointer)
        return b.convert(b.convert(value, Scalar::Ptr, Scalar::U64),
                         Scalar::U64, *scalar);
    Scalar wide = Scalar::U64;
    if (context.is_signed(integral.representation()))
        wide = Scalar::I64;
    /* (an address of 32 bits: the integer's low ones) */
    if (word_bytes() == 4) {
        value = b.convert(value, *scalar, Scalar::U32);
        scalar = Scalar::U32;
        wide = Scalar::U64;
    }
    return b.convert(b.convert(value, *scalar, wide), wide, Scalar::Ptr);
}

/* a variable's object: a local's slot, or a symbol's address */
Value Lowering::variable_address(Variable v, Location at, FunctionBuilder &b)
{
    if (auto slot = locals[v.index()])
        return *slot;
    auto symbol = variable_symbol(v);
    if (symbol && v.is_thread_local())
        return back_end.thread_address(*symbol, v.is_defined(), b);
    if (symbol)
        return b.symbol_address(symbol->reference());
    /* (why it has none was reported with its definition) */
    if (v.specialization()) {
        failed = true;
        return b.integer(vir::Type::Ptr, 0);
    }
    /* (as static_object() has reported) */
    if (v.storage_duration() == StorageDuration::Static) {
        failed = true;
        return b.integer(vir::Type::Ptr, 0);
    }
    if (v.constant_state() == ConstantState::Constant)
        return uncaptured_constant(v, b);
    refuse(at, "abi:calls",
           "reading a parameter of a function whose parameters are not all "
           "scalars");
    return b.integer(vir::Type::Ptr, 0);
}

/* a refusal in a function's body: the function is not emitted */
/* [ext:gnu_attributes]: an always_inline function of more of x86's features
   than its caller has cannot be inlined there, as clang */
void Lowering::check_inlined_features(Function f, Location at)
{
    if (back_end.target() != vir::Target::X8664linux || !building)
        return;
    SymbolAttributes asked = asked_of(f);
    if (!asked.always_inline || !asked.target)
        return;
    Symbol callee = function_symbol(f);
    size_t length = 0;
    const char *next = context.spelling(*asked.target, &length);
    const char *end = next + length;
    while (next < end) {
        /* (a name of the comma-separated list, without its quotes and
           spaces) */
        std::array<char, 32> feature = {};
        size_t size = 0;
        for (; next < end && *next != ','; next++)
            if (*next != ' ' && *next != '"' && size + 1 < feature.size())
                feature[size++] = *next;
        next++;
        if (back_end.has_x86_feature(callee, feature.data()) &&
            !back_end.has_x86_feature(*building, feature.data())) {
            context.ill_formed(at, "ext:gnu_attributes",
                               "an always_inline function requires the target "
                               "feature '{}', which its caller is compiled "
                               "without",
                               feature.data());
            failed = true;
            return;
        }
    }
}

void Lowering::refuse(Location at, const char *subclause, const char *what)
{
    context.not_yet(at, subclause, what);
    failed = true;
}

} // namespace cplusplus::sema

} // extern "C++"
