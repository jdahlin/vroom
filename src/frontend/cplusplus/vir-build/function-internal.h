/*
 * function-internal.h: what the files of function.cpp's split share: the
 * emitter of one function (doc/PLAN-cxx-vir.md CV2) and its helper types.
 */
#pragma once
#include "common/int128.h"
#include "frontend/cplusplus/vtable-layout.h"
#include "frontend/c/ast-builder.h"
#include "codegen.h"
#include "../cplusplus-internal.h"
#include "frontend/cplusplus/constant-data.h"
#include "frontend/cplusplus/sema/class.h"

#include <algorithm>
#include "common/keep-extremum.h"
#include <bit>
#include <limits>

#include "common/softfloat.h"
#include "vir/register-allocation.h"

namespace cplusplus::codegen::virbuild
{
constexpr double positive_infinity = std::numeric_limits<double>::infinity();

using ::codegen::gen::Binary;
using ::codegen::gen::Compare;
using ::codegen::gen::Field;
using ::codegen::gen::FunctionBuilder;
using ::codegen::gen::Label;
using ::codegen::gen::Passing;
using ::codegen::gen::Place;
using ::codegen::gen::Runtime;
using ::codegen::gen::Scalar;
using ::codegen::gen::Signature;
using ::codegen::gen::Value;

/* an automatic variable's object; a reference's holds the address of the
   object it refers to */
struct AsmOperand;

struct Local {
    Optional<sema::Declared> entity;
    Place place;
    bool reference = false;
    /* a class or array object: the slot is the object */
    bool object = false;
    QualifiedType referee;
};

struct Address {
    Value at;
    uint32_t align = 1;
};

/* [expr.new]/28: a placement argument's node, evaluated once for the
   allocation function and the deallocation one: its value, or a glvalue's
   address */
struct Saved {
    SemanticIndex node;
    Value value;
    Address address;
};

/* one entry of the stack of what leaving destroys, in the order made
   ([stmt.dcl]/2, [except.ctor]/3) */
struct Cleanup {
    Value object;
    Optional<sema::Function> destructor;
    /* a base subobject's sub-VTT, none for a complete object */
    Value vtt;
    /* ... or the deallocation of a new-expression's storage
       ([expr.new]/25): its call node, object the pointer */
    SemanticIndex deallocation;
    /* ... its placement arguments: saved[first .. first + count) */
    uint32_t saved_first = 0, saved_count = 0;
    /* ... an array's, with its element count (ArrayCount nodes) */
    Value elements;
    /* a cleanup function that may throw */
    bool function_throws = false;
    /* ... or the function of a cleanup attribute, given object */
    uint32_t function = 0;
    /* ... or the __cxa_guard_abort of a static's guard (object) */
    uint32_t abort = 0;
    /* an array (step not 0): count elements step bytes apart, or as many
       as the counter built holds; the last first */
    uint64_t count = 0, step = 0;
    Value built;
    /* a temporary made on one path of its full-expression: destroyed if
       this byte is set */
    Value flag;
    /* run by a landing pad alone */
    bool eh_only = false;
    /* [class.temporary]/6: outlives its full-expression */
    bool extended = false;
    /* an argument the callee will destroy: gone when it is called */
    bool argument = false;
    /* an element of the initializer list at this depth, 0: none */
    uint32_t list = 0;
    /* ... or the stack given back to object, a stacksave's value (a
       variable length array's scope): nothing for a landing pad */
    bool stack = false;
    /* a parameter relocated to a callee, which destroys it: nothing */
    bool handed_on = false;
};

/* a landing pad to be emitted after the body: it destroys
   pad_cleanups[first .. first + count), last first, and resumes */
struct Pad {
    Label label;
    uint32_t first = 0, count = 0;
    /* of a try's pad: the innermost try it is in */
    uint32_t scope = 0;
};

/* a try block being built: the cleanups from mark on are inside it, and
   its pads are try_pads[first_pad ..].  A pad leaves the exception and the
   selector in the two places and goes to dispatch */
struct TryScope {
    uint32_t mark = 0, first_pad = 0;
    Optional<const SemanticNode &> handlers;
    /* [dcl.fct.def.coroutine]/4: the try around a coroutine's body, whose
       handler catch (...) calls the promise's unhandled_exception (no
       handlers node) */
    bool coroutine_catch_all = false;
    Label dispatch;
    Place exception, selector;
    /* an inner try's dispatch goes on to this one's */
    bool reached = false;
};

/* one more for the scope's duration */
struct Counted {
    explicit Counted(uint32_t &n) : count(n)
    {
        count++;
    }
    Counted(const Counted &) = delete;
    Counted &operator=(const Counted &) = delete;
    ~Counted()
    {
        count--;
    }
    uint32_t &count;
};

/* how an argument, parameter or result is passed: a scalar (a reference
   as its address), an aggregate as classified, or a class that is
   non-trivial for calls by the address of the object ([abi:calls]) */
struct Argument {
    QualifiedType type;
    Scalar scalar = Scalar::I64;
    bool aggregate = false, indirect = false;
    Passing passing;
};

/* a glvalue's address and the alignment known of it */

/* where break and continue go, and the cleanups live outside the loop */
struct Loop {
    Label exit, next;
    uint32_t cleanups = 0;
    /* ... those live outside what continue leaves: with them a variable
       the loop's condition declares */
    uint32_t next_cleanups = 0;
    /* a switch: break only ([stmt.break]); continue is its loop's */
    bool is_switch = false;
};

/* a case or default label of the switch being built, and its place */
struct CaseTarget {
    SemanticIndex node;
    Label label;
};

/* an always_inline function whose body is being built in place of a call:
   where its returns go, what they leave in place and the value they give */
struct Inlined {
    EntityIndex function;
    Label exit;
    Place result;
    bool has_result = false;
    /* the result is initialized in the object at result.address */
    bool in_object = false;
    /* [class.copy.elision]/1.1: the body's variable that is the result */
    EntityIndex named;
    uint32_t cleanups = 0;
    /* how many try blocks were open when it was entered */
    uint32_t tries = 0;
};

/* what a classification builtin asks of a long double */
enum class WideClass : uint8_t {
    Zero,
    Subnormal,
    Normal,
    Nan,
    Infinite,
    Finite,
    Negative
};

/* a builtin's spelling, taken apart by its family */
struct Name {
    const char *text = "";
    size_t length = 0;
    bool operator==(const char *other) const
    {
        return strlen(other) == length && !memcmp(text, other, length);
    }
    bool starts_with(const char *prefix) const
    {
        size_t n = strlen(prefix);
        return n <= length && !memcmp(text, prefix, n);
    }
    bool contains(const char *part) const
    {
        for (size_t i = 0; i < length; i++)
            if (from(i).starts_with(part))
                return true;
        return false;
    }
    Name from(size_t n) const
    {
        return {.text = text + n, .length = length - n};
    }
};

/* the fundamental types VIR has no operations on, kept as objects */
enum class Wide : uint8_t {
    None,
    Signed128,
    Unsigned128,
    Quad,
    X87,
    Half,
    Bfloat,
};

inline bool is_int128(Wide w)
{
    return w == Wide::Signed128 || w == Wide::Unsigned128;
}

/* AAPCS64 and SysV x86-64 3.2.3: __int128 in two general registers (an
   even pair, AAPCS64 C.8), binary128 in one vector register, x87 long
   double in memory (a result in st(0)), a half in a floating register */
QualifiedType unqualified(QualifiedType t);

inline Passing passing_of(Wide w, bool x64, bool result, bool microsoft = false)
{
    Passing out;
    out.kind = Passing::Kind::Registers;
    out.pieces = 1;
    out.size = 16;
    out.align = 16;
    out.classes[0] = vir::VirClassV128;
    if (is_int128(w) && microsoft) {
        /* (Microsoft's: an argument by the address of a copy, a result in
           xmm0) */
        if (!result) {
            out.kind = Passing::Kind::Memory;
            out.pieces = 0;
        }
    } else if (is_int128(w)) {
        out.pieces = 2;
        out.classes[0] = out.classes[1] = vir::VirClassInt;
        out.offsets[1] = 8;
    } else if (w == Wide::X87 && result) {
        out.x87 = true;
    } else if (w == Wide::X87 && x64) {
        out.kind = Passing::Kind::Memory;
        out.pieces = 0;
    } else if (w == Wide::Half || w == Wide::Bfloat) {
        out.size = out.align = 2;
        out.classes[0] = vir::VirClassF32;
    }
    return out;
}

/* an argument of a run-time helper: a wide object, or the scalar v */
struct Operand {
    Wide wide = Wide::None;
    Address at = {};
    Value v;
    Scalar scalar = Scalar::I32;
};

inline bool comparison_of(PreprocessingOpOrPunc op, Compare &c)
{
    switch (op) {
    case PreprocessingOpOrPunc::EqualEqual:
        c = Compare::Eq;
        return true;
    case PreprocessingOpOrPunc::ExclamationEqual:
        c = Compare::Ne;
        return true;
    case PreprocessingOpOrPunc::Less:
        c = Compare::Lt;
        return true;
    case PreprocessingOpOrPunc::LessEqual:
        c = Compare::Le;
        return true;
    case PreprocessingOpOrPunc::Greater:
        c = Compare::Gt;
        return true;
    case PreprocessingOpOrPunc::GreaterEqual:
        c = Compare::Ge;
        return true;
    default:
        return false;
    }
}

/* the integer place of s's bits at at */
Place atomic_place(Value at, Scalar s);

bool has_filter(const Entity &x);

/* a pointer to a data member inside an object: its offset and its size (the ABI's: 4 for
   Microsoft's, a ptrdiff_t for Itanium's and MinGW's) */
struct NullMemberPointer {
    uint64_t offset;
    uint64_t size;
};

class Emitter
{
  public:
    Emitter(const FunctionRequest &request, bool with_flags)
        : r(request), a(request.analysis), constants(request.constants),
          clears_flags(with_flags)
    {
    }
    /* a conditional temporary was met by a build that clears no flags at
       entry: to be built again */
    bool needs_flags = false;
    bool build(vir::Function *f);
    bool build_thunk(vir::Function *f);
    void return_adjusted(Value v, QualifiedType function);
    bool build_deleting(vir::Function *f);
    bool build_calls(vir::Function *f);
    bool build_destroy_array(vir::Function *f);
    bool build_thread_wrapper(vir::Function *f);
    /* [dcl.fct.def.coroutine] (coroutines.cpp, doc/PLAN-cxx-coroutines.md):
       the resume and destroy functions of a coroutine, whose frame is
       [resume, destroy | promise | state | parameters | ...] */
    bool build_coroutine_resume(vir::Function *f);
    bool build_coroutine_destroy(vir::Function *f);
    /* the guard of static variable e: the unit's dynamic initialization has
       its own */
    bool guard_of(sema::Declared e, StaticGuard *out)
    {
        if (r.global_guard)
            return r.unit.global_guard(e, out);
        return r.unit.static_guard(e, out);
    }
    bool build_initializer(vir::Function *f);
    /* the entry block that clears the conditional temporaries' flags (when
       this build clears them) and the tail every built function shares */
    void open_entry(Label &entry, Label &start);
    bool finish_function(Label entry, Label start);
    /* the first refusal's reason; "": none */
    const char *why = "";
    /* it has an array or class object among its variables: what the stack
       protector guards, with the addresses taken */
    bool stack_object = false;
    /* what the stack protector needs to know of the built function */
    void protector_facts(::codegen::gen::NamedBlocks &out) const
    {
        out.stack_object = stack_object;
        out.unprotected =
            a.entity_table[r.function].gnu_flags.has(GnuFlag::NoStackProtector);
    }

  private:
    const FunctionRequest &r;
    const SemanticAnalysis &a;
    /* which initializers are constant data, which references name objects
       of static storage */
    ConstantData &constants;
    bool clears_flags;
    /* -ftrivial-auto-var-init=zero applies to the local x */
    bool auto_zeroed(const Entity &x) const
    {
        return r.auto_zero && !x.gnu_flags.has(GnuFlag::Uninitialized);
    }
    bool instrumented = false;
    Optional<FunctionBuilder &> b;
    /* the blocks being built, and the bytes of their locals: a block's
       storage is free again after it ([basic.stc.auto]/1) */
    uint32_t block_depth = 0;
    uint64_t block_bytes = 0;
    /* inside a pad's cleanups, whatever blocks are built there */
    bool pad_storage = false;
    /* the slot of a variable or temporary of the innermost block */
    Value local_slot(uint64_t size, uint32_t align)
    {
        if (!block_depth || pad_storage)
            return b->slot(size, align);
        uint64_t at = (block_bytes + align - 1) / align * align;
        block_bytes = at + size;
        return b->slot(size, align, static_cast<int64_t>(at));
    }
    OwnedArray<Local> locals;
    OwnedArray<Loop> loops;
    OwnedArray<CaseTarget> case_targets;
    OwnedArray<Cleanup> cleanups;
    OwnedArray<Pad> pads;
    OwnedArray<Cleanup> pad_cleanups;
    /* a value a landing pad reads, and the slot that holds it (a pad is
       given no moves on its unwind edges, SPEC-vir.md 8.8): stored at each
       call that may unwind to a pad */
    struct Home {
        uint32_t id = 0;
        Value slot;
    };
    OwnedArray<Home> homes;
    static bool homeable(Value v)
    {
        return v.id && (v.type == vir::Type::Ptr || v.type == vir::Type::I64 ||
                        v.type == vir::Type::I32);
    }
    static Scalar home_scalar(vir::Type t)
    {
        if (t == vir::Type::I32)
            return Scalar::I32;
        if (t == vir::Type::I64)
            return Scalar::I64;
        return Scalar::Ptr;
    }
    void store_home(Value v);
    void store_homes();
    Value pad_value(Value v);
    /* the placement arguments, and those in use */
    OwnedArray<Saved> saved;
    uint32_t saved_first = 0, saved_count = 0;
    Optional<const Saved &> saved_node(SemanticIndex index) const
    {
        for (uint32_t i = saved_first; i < saved_first + saved_count; i++)
            if (saved[i].node == index)
                return saved[i];
        return none_value;
    }
    /* the x86 builtin n as its stencil's asm: the result and the operands in
       one block at multiples of 16, the result first, its address in rdi */
    Value stencil_call(const SemanticNode &n, const Stencil &s,
                       Optional<const Address &> into);
    /* x86-64's functions that are one instruction without vector operands
       (_mm_pause, rdtsc), as asm; false: name is none of them */
    bool x86_instruction(const SemanticNode &n, const Name &name, Value &out);
    /* the SSE builtins the C front end expands into lanes
       (builtins-x86.cpp); false: name is none of them, or refused */
    bool x86_lanes(const SemanticNode &n, const Name &whole,
                   Optional<const Address &> into, Value &out);
    /* __builtin_ia32_pcmpistr[i,m,a,c,o,s,z]128 and pcmpestr...: the
       instruction on fixed registers, as the C lowering's */
    bool x86_string_compare(const SemanticNode &n, const Name &whole,
                            Optional<const Address &> into, Value &out);
    /* false: an argument that cannot be kept (refused if why is set) */
    bool save_placement(const SemanticNode &call);
    /* the pad of a function that cannot throw ([except.terminate]) */
    Label terminate_pad;
    /* [except.spec] a dynamic exception specification: every pad has its
       filter, and calls std::unexpected for what it does not allow */
    std::array<uint32_t, 64> filter_types = {};
    uint32_t filter_count = 0, unexpected_symbol = 0;
    bool filtered() const;
    uint32_t begin_catch_symbol = 0, terminate_symbol = 0;
    uint32_t end_catch_symbol = 0, rethrow_symbol = 0;
    /* the unwind label of a call that may throw made now; false: no pad can
       run the cleanups from here (a partly built object, subobjects of a
       structor, an inlined non-throwing function, no EH symbols) */
    bool unwind_pad(Label &pad);
    bool pad_runs(const Pad &p, uint32_t mark) const;
    bool stays_inside(size_t i) const;
    bool emit_pads();
    /* where the call a cleanup makes unwinds to, in place of unwind_pad's:
       taken by that call */
    Label cleanup_pad;
    bool cleanup_pad_set = false;
    /* the slot an array's destruction counts down in, where its pad destroys
       the elements left ([except.ctor]/3) */
    Value elements_left;
    /* a destructor's members and bases being destroyed */
    bool destroying_subobjects = false;
    bool may_throw(const Cleanup &c) const;
    /* the cleanup at i run on a normal exit: if it throws, those below it,
       and the extended temporaries above, are run */
    bool exit_cleanup(size_t i);
    /* a destructor's member and base destruction, run on every return */
    Label epilogue;
    bool has_epilogue = false;
    /* ... whose subobjects are cleanups of its pads (subobject_cleanups) */
    bool epilogue_cleaned = false;
    /* array members being built whose elements no pad destroys yet */
    uint32_t partial = 0;
    /* the initializer lists being initialized */
    uint32_t lists = 0;
    /* the prvalue whose temporary a reference variable extends */
    SemanticIndex extending;
    /* [class.temporary]/6: the temporaries that reference members of the
       aggregate variable being initialized extend */
    OwnedArray<SemanticIndex> extended_members;
    void extend_members(SemanticIndex list);
    bool take_extended(SemanticIndex index);
    /* in a variable's initializer, outside its calls: an initializer_list's
       backing array lives as long as the variable ([dcl.init.list]/6) */
    bool extend_arrays = false;
    /* [ext:clang_musttail] the call a musttail return makes, pending until
       call_symbol takes it; the returns met and the tail calls made */
    Optional<const SemanticNode &> tail_node;
    bool pending_tail = false;
    uint32_t tail_wanted = 0, tails = 0;
    /* [over.match.oper]/2: the next call_symbol's arguments are an
       assignment operator's, the right one evaluated first */
    bool right_first = false;
    /* the next call_symbol is of a constructor or destructor */
    bool pending_structor = false;
    /* [abi] Apple's arm64 constructors and destructors return this: the
       incoming this of one being built, else none */
    Value returned_this;
    /* a virtual call whose object is evaluated after the arguments: the
       vtable slot the callee is then loaded from */
    int64_t late_slot = -1;
    /* in a constructor's mem-initializers */
    bool initializing_members = false;
    /* [ext:clang_source_location] inside a default argument, the call it
       belongs to */
    TokenIndex call_site_at;
    Optional<sema::Declared> call_site_function;
    class CallSite
    {
      public:
        CallSite(Emitter &e, const SemanticNode &n)
            : emitter(e), outer_at(e.call_site_at),
              outer_function(e.call_site_function)
        {
            if (n.kind == SemanticNode::Kind::DefaultArgument && !outer_at) {
                e.call_site_at = n.at;
                e.call_site_function = n.declared_or_none_b();
            }
        }
        CallSite(const CallSite &) = delete;
        CallSite &operator=(const CallSite &) = delete;
        ~CallSite()
        {
            emitter.call_site_at = outer_at;
            emitter.call_site_function = outer_function;
        }

      private:
        Emitter &emitter;
        TokenIndex outer_at;
        Optional<sema::Declared> outer_function;
    };
    /* the flags of conditional temporaries, cleared at entry */
    OwnedArray<Value> temporary_flags;
    /* the cleanup of the t at object (an array's every element); false: no
       destructor */
    bool cleanup_of(QualifiedType t, Value object, Cleanup &c) const;
    void built_element(QualifiedType t, Value object);
    bool run(const Cleanup &c);
    /* removes the entries from mark on that gone() picks */
    template <class Pick> void forget(size_t mark, Pick gone)
    {
        size_t kept = mark;
        for (size_t i = mark; i < cleanups.size(); i++)
            if (!gone(cleanups[i]))
                cleanups[kept++] = cleanups[i];
        cleanups.resize(kept);
    }
    /* a constructor's members and bases built so far, destroyed if it
       throws ([except.ctor]/3); constructed_members: one in a form no pad
       destroys yet */
    SemanticIndex late_object;
    /* place() asks member() for a bit-field's first byte */
    bool bits_wanted = false;
    /* the labels of the function's identifiers */
    struct NamedLabel {
        uint32_t identifier = 0;
        Label label;
        /* once placed: the cleanups live there, and whether the named
           return object is */
        bool placed = false, named = false;
        /* its address is named to the code generator (a block of computed
           gotos' targets) */
        bool referenced = false;
        uint32_t depth = 0;
    };
    OwnedArray<NamedLabel> named_labels;
    /* where the labels and forward gotos of the body being built begin: an
       inlined body's are its own, made anew at each call */
    size_t label_scope = 0, goto_scope = 0;
    NamedLabel &named_label(uint32_t identifier)
    {
        for (size_t i = label_scope; i < named_labels.size(); i++)
            if (named_labels[i].identifier == identifier)
                return named_labels[i];
        named_labels.append({.identifier = identifier, .label = b->label()});
        return named_labels.back();
    }
    /* a goto forward that may leave objects: what was live at it, run on a
       way of its own once its label says what stays */
    struct ForwardGoto {
        uint32_t identifier = 0;
        Label from;
        uint32_t first = 0, count = 0;
        bool named = false;
        /* the try blocks it is in */
        uint32_t tries = 0;
    };
    OwnedArray<ForwardGoto> forward_gotos;
    OwnedArray<Cleanup> goto_cleanups;
    bool goto_statement(const SemanticNode &n);
    bool identifier_label(const SemanticNode &n);
    /* the enclosing array loop's index */
    Value array_index;
    /* [ext:clang_vla] the byte size of each variable length array declared,
       by its type, in a slot */
    struct VariableArray {
        TypeIndex type;
        Value bytes;
    };
    OwnedArray<VariableArray> variable_arrays;
    bool asm_statement(const SemanticNode &n);
    bool asm_constant(SemanticIndex index, int64_t &out) const;
    bool asm_address_constant(SemanticIndex index) const;
    bool asm_register_operand(SemanticIndex index, AsmOperand &made);
    bool jump_allowed();
    bool variable_array(sema::Variable e, QualifiedType t);
    Value variable_size(const SemanticNode &n);
    bool evaluate_bounds(QualifiedType t);
    Value bytes_of(QualifiedType t);
    /* inside an expression statement, whose temporaries are destroyed at
       its end ([class.temporary]/4), and not in a part of it evaluated
       conditionally or repeatedly */
    bool full_expression = false;
    uint32_t branches = 0;
    /* -g: the location code is appended at, and whether an always_inline
       body being built is a nodebug function's, which stays there */
    uint32_t location = 0;
    bool nodebug_inline = false;
    /* the temporary of type t at object, constructed or about to be: its
       destruction at the end of the full-expression */
    bool can_destroy_temporary(QualifiedType t) const;
    /* a full-expression being evaluated: end() destroys its temporaries;
       leaving the scope forgets them */
    class FullExpression
    {
      public:
        explicit FullExpression(Emitter &e)
            : emitter(e), mark(e.cleanups.size()), outer(e.full_expression),
              outer_branches(e.branches), kept(e.keep_temporaries)
        {
            e.full_expression = true;
            e.branches = 0;
            e.keep_temporaries = false;
        }
        FullExpression(const FullExpression &) = delete;
        FullExpression &operator=(const FullExpression &) = delete;
        ~FullExpression()
        {
            emitter.full_expression = outer;
            emitter.branches = outer_branches;
            if (!kept && emitter.cleanups.size() > mark)
                emitter.cleanups.resize(mark);
        }
        bool end()
        {
            if (kept)
                return true;
            if (!emitter.b->is_terminated())
                for (auto i = emitter.cleanups.size(); i-- > mark;) {
                    const Cleanup &c = emitter.cleanups[i];
                    if (!c.eh_only && !c.extended && !emitter.exit_cleanup(i))
                        return false;
                }
            emitter.forget(mark, [](const Cleanup &c) { return !c.extended; });
            for (size_t i = mark; i < emitter.cleanups.size(); i++)
                emitter.cleanups[i].extended = false;
            mark = emitter.cleanups.size();
            return true;
        }

      private:
        Emitter &emitter;
        uint32_t mark;
        bool outer;
        uint32_t outer_branches;
        bool kept;
    };
    /* [expr.await]/3: the awaiter's initializer is no full-expression: the
       operand's temporaries live to the end of the one the await is in,
       across the suspension (the next FullExpression leaves them to it) */
    bool keep_temporaries = false;
    void temporary_made(QualifiedType t, Value object);
    /* [class.temporary]/6: the node whose temporary a reference bound to
       the glvalue index extends (the C lowering's bound_temporary) */
    SemanticIndex bound_temporary(SemanticIndex index) const;
    /* [ext:gnu_statement_expressions] the statements of n, then last() for
       the value, while the block's locals live; the statements are
       full-expressions of their own */
    template <class Last>
    bool statement_expression(const SemanticNode &n, Last last)
    {
        auto expression = n.as<SemanticNode::Kind::StatementExpression>();
        auto block =
            node(expression.substatement()).as<SemanticNode::Kind::Block>();
        auto mark = cleanups.size();
        bool outer = full_expression, outer_arrays = extend_arrays;
        uint32_t outer_branches = branches;
        SemanticIndex outer_extending = extending;
        OwnedArray<SemanticIndex> outer_members(std::move(extended_members));
        full_expression = false;
        extend_arrays = false;
        branches = 0;
        extending = {};
        NodeList items = a.semantics.nodes(block.statements_first());
        for (uint32_t i = 0; i < block.statements_count(); i++)
            if (!statement(items[i]))
                return false;
        /* (the value's temporaries, destroyed before the locals) */
        if (expression.result()) {
            FullExpression result(*this);
            if (!last() || !result.end())
                return false;
        }
        if (!leave(mark, true))
            return false;
        full_expression = outer;
        extend_arrays = outer_arrays;
        branches = outer_branches;
        extending = outer_extending;
        extended_members = std::move(outer_members);
        return true;
    }
    bool constructed_members = false;
    bool member_initializations(SemanticIndex block);
    bool object_remaining(SemanticIndex index, bool closest,
                          uint64_t &remaining) const;
    bool designated_offset(SemanticIndex index, EntityIndex &root,
                           uint64_t &offset) const;
    bool member_remaining(SemanticIndex lvalue, bool closest,
                          uint64_t &remaining) const;
    /* __builtin_object_size's bounds of a pointer or an lvalue: the whole
       object (-1 unknown), the subobject, the offset into them */
    struct ObjectBound {
        int64_t whole = -1, sub = -1, offset = 0;
        bool storage = false;
        QualifiedType storage_type;
    };
    bool flexible_member(sema::Field member) const;
    static bool scaled_offset(uint64_t count, uint64_t step, int64_t &offset);
    bool lvalue_bound(SemanticIndex index, ObjectBound &bound, unsigned mode,
                      unsigned depth) const;
    bool pointer_bound(SemanticIndex index, ObjectBound &bound, unsigned mode,
                       unsigned depth) const;
    bool object_bound_size(SemanticIndex pointer, unsigned mode,
                           uint64_t &size) const;
    bool small_constant(SemanticIndex index, uint64_t &value) const;
    bool subobject_cleanups(SemanticIndex block, bool complete = false);
    /* inside a new-expression's initialization, whose exception would free
       the memory ([expr.new]/26): no landing pad yet */
    uint32_t allocations = 0;
    /* the enclosing new or delete's pointer (allocated nodes) */
    Value allocated;
    /* the class object whose elements a list is initializing */
    Value aggregate_object;
    /* the complete object whose base subobject the next list is, and the
       subobject's offset in it; no entity: a complete object's */
    Optional<sema::Class> list_complete;
    uint64_t list_offset = 0;
    /* ... and an array's element count (ArrayCount nodes), an i64 */
    Value array_count;
    Scalar result_scalar = Scalar::I64;
    bool has_result = false;
    /* the function's result, and an sret result's address */
    Argument result_argument;
    Value result_object;
    /* the calls being inlined, the innermost last */
    OwnedArray<Inlined> inlined;
    /* false: the call is to be made as any other; true: its value is in
       out, or it was refused */
    bool inline_call(const SemanticNode &n, sema::Function e,
                     Optional<const Address &> into, Value &out);
    bool inline_return(const SemanticNode &n);
    /* [class.copy.elision]/1.1 (clang's NRVO): the variable every return
       statement returns, built in the result object (named_object: the
       caller's, or the slot its pieces are returned from) */
    Optional<sema::Variable> named_return;
    Address named_object;
    /* it is declared and has a destructor (named_destructor) */
    bool named_destroyed = false;
    /* ... in an inner block: destroyed when the block is left, unless by
       the return, which sets this byte (named_flag) to 0 */
    bool named_inner = false;
    Value named_flag;
    /* ... and the byte landing pads read in its place, cleared once the
       return has left its scopes: an exception from a destructor of one
       still destroys the returned object ([except.ctor]/2) */
    Value named_pad_flag;
    struct PadFlag {
        uint32_t normal = 0;
        Value pad;
    };
    OwnedArray<PadFlag> pad_flags;
    OwnedArray<TryScope> tries;
    OwnedArray<Pad> try_pads;
    /* [except.handle] around what is built between the two, the handlers of
       node handlers; rethrown: of a constructor's or destructor's
       function-try-block ([except.handle]/14) */
    void begin_try(const SemanticNode &handlers);
    /* the catch types of the tries around this point, innermost first,
       0 (catch (...)) last */
    bool catch_clauses(size_t innermost, OwnedArray<uint32_t> &clauses);
    bool handler(const SemanticNode &h, Value exception, bool rethrown);
    bool rethrow();
    bool throw_expression(const SemanticNode &n);
    /* what __cxa_begin_catch gave the handler being built */
    Value caught;
    void keep_handler_typeinfo(const SemanticNode &handlers);
    bool end_try(const SemanticNode &handlers, bool rethrown);
    /* the pad's cleanups, last first */
    /* handled: the pad branches to a handler of this frame, so a variable
       length array's storage is released too */
    bool run_pad_cleanups(const Pad &p, bool handled);
    void clear_pad_flag(Value normal);
    Optional<sema::Function> named_destructor;

    /* every refusal goes through here: the first reason is kept */
    bool refuse(const char *reason)
    {
        if (!*why)
            why = reason;
        return false;
    }
    Value refused(const char *reason)
    {
        refuse(reason);
        return {};
    }
    const SemanticNode &node(SemanticIndex n) const
    {
        return a.semantics[n];
    }
    /* [except.spec]/2: before C++17 the specification is no part of the
       function's type: the entity's own says whether it cannot throw */
    bool function_cannot_throw(const Entity &f) const
    {
        return record(f.type).non_throwing ||
               f.exceptions.allows == ExceptionSpecification::Allowance::None;
    }
    const Type &record(QualifiedType t) const
    {
        return a.type_table[t.unqualified()];
    }
    bool scalar_of(QualifiedType t, Scalar &s) const;
    bool data_member_pointer(QualifiedType t) const;
    bool null_member_pointers(QualifiedType t, uint64_t base,
                              OwnedArray<NullMemberPointer> &offsets) const;
    bool member_function_pointer(QualifiedType t) const;
    /* a value that lives in memory: a class, or a pointer to member
       function's pair */
    bool in_memory(QualifiedType t) const;
    bool bool_vector(QualifiedType t) const;
    bool half_vector(QualifiedType t) const;
    bool volatile_wide(QualifiedType t) const;
    bool lone_half(QualifiedType t) const;
    bool needs_even_pair(QualifiedType t) const;
    void volatile_copy(const Address &to, const Address &from, uint64_t size);
    Value bool_lane(const SemanticNode &n, Scalar s);
    Value bool_reduction(const SemanticNode &n, Scalar s);
    /* a GNU or extended vector kept as an object (not volatile, whose
       copies would not be one access) */
    bool vector(QualifiedType t) const;
    /* the VIR type of a vector of that many bytes held in one register,
       else Void */
    vir::Type whole_vector(uint64_t bytes) const;
    vir::Type integer_vector(uint64_t bytes) const;
    void copy_object(const Address &to, const Address &from, QualifiedType t);
    /* the x86 instruction of elementwise builtin kind on a vector of
       lanes s */
    bool elementwise_operator(uint8_t kind, Scalar s, uint64_t bytes,
                              uint32_t &code) const;
    /* a builtin that is one x86 operator on its operands */
    Value operator_call(const SemanticNode &n, const ::codegen::X86Operator &op,
                        Optional<const Address &> into);
    void shuffled(const Address &x, const ::codegen::X86Shuffle &s,
                  const Address &first, const Address &second);
    bool vector_compare(const Address &x, vir::Type type,
                        PreprocessingOpOrPunc op, const Address &first,
                        QualifiedType first_type, const Address &second,
                        Scalar mask);
    /* x = the operator code of the vectors at first and second */
    void vector_operator(const Address &x, vir::Type type, uint32_t code,
                         const Address &first, const Address &second);
    /* pblendvb: the second's bytes where the third's high bit is set */
    bool blend_bytes(const SemanticNode &n, Optional<const Address &> into,
                     Value &out);
    bool vector_passing(QualifiedType t, bool result, Passing &out) const;
    bool vector_binary(const Address &x, QualifiedType t,
                       PreprocessingOpOrPunc op, SemanticIndex left,
                       SemanticIndex right);
    bool vector_operand(SemanticIndex index, Address &x);
    bool vector_side(SemanticIndex index, QualifiedType other, Address &x,
                     QualifiedType &type);
    bool vector_apply(const Address &x, QualifiedType t,
                      PreprocessingOpOrPunc op, const Address &first,
                      QualifiedType first_type, const Address &second,
                      QualifiedType second_type);
    bool vector_lanes(const Address &x, QualifiedType t,
                      PreprocessingOpOrPunc op, const Address &first,
                      QualifiedType first_type, const Address &second,
                      QualifiedType second_type);
    bool vector_unary(const Address &x, QualifiedType t,
                      PreprocessingOpOrPunc op, SemanticIndex operand);
    bool vector_builtin(const Address &x, QualifiedType t,
                        const SemanticNode &n);
    Value scalar_builtin(const SemanticNode &n, Scalar s);
    Value elementwise(uint8_t kind, Value x, Value y, Scalar s);
    Value elementwise_bits(uint8_t kind, Scalar s, Value x, Value y, Value z,
                           uint32_t count);
    Value choose(Value first_wins, Value x, Value y);
    Value load_lane(const Address &x, Scalar s, uint64_t i);
    Value lane_mask(Value truth_value, Scalar to);
    /* a fundamental type kept as an object: __int128, long double,
       __float128 and the halves */
    bool structors_return_this() const
    {
        return r.target == vir::Target::A64Darwin;
    }
    bool wide(QualifiedType t) const;
    Wide wide_kind(QualifiedType t) const;
    /* a call of helper h: its wide result stored at into, or its scalar
       result of type s */
    Value runtime_call(Runtime h, Wide result, Optional<const Address &> into,
                       Scalar s, const Operand &first,
                       Optional<const Operand &> second = {});
    Value word_at(const Address &x, uint32_t i);
    void store_words(const Address &x, Value low, Value high);
    Value half_to_float(Wide w, const Address &x, Scalar to);
    bool round_half(const Address &out, Wide w, Value v, Scalar from);
    bool wide_from_scalar(const Address &out, Wide to, Value v, Scalar from);
    Value x87_power_of_two(uint32_t bits);
    Value wide_to_scalar(const Address &x, Wide from, Scalar to);
    Value wide_truth(const Address &x, Wide w);
    bool wide_convert(const Address &out, Wide to, const Address &x, Wide from);
    /* node index (wide or scalar) converted to the wide type at out */
    bool wide_converted(const Address &out, Wide to, SemanticIndex index);
    bool wide_operand(SemanticIndex index, Address &x);
    /* a shift count, of a scalar or an __int128 operand, as an i32 */
    Value shift_count(SemanticIndex index);
    /* out = x op y; a shift's count is count, not y */
    bool wide_apply(const Address &out, Wide w, PreprocessingOpOrPunc op,
                    const Address &x, const Address &y, Value count);
    void wide_shift(const Address &out, Wide w, bool left, const Address &x,
                    Value count);
    Value wide_compare(Compare c, Wide w, const Address &x, const Address &y);
    bool wide_constant(const Address &out, Wide w, const SemanticNode &n);
    void store_quad(const Address &out, Wide w, common::F128U q);
    bool nan_literal(SemanticIndex argument, int fraction, bool signaling,
                     common::F128U &q) const;
    bool wide_initialize(const Address &x, QualifiedType t, SemanticIndex init,
                         bool &handled);
    bool wide_increment(const SemanticNode &n, Address &object,
                        Optional<const Address &> old);
    bool wide_compound(const SemanticNode &n, Place &p);
    bool three_way(const Address &x, QualifiedType t, const SemanticNode &n);
    bool wide_passing(QualifiedType t, bool result, Passing &out) const;
    /* the pair at x initialized by node init */
    bool initialize_member_function(const Address &x, SemanticIndex init);
    uint64_t member_function_size = 0;
    /* the bits of adj the virtual flag takes: arm64's representation has
       it there, x86-64's in ptr */
    int64_t adj_shift() const
    {
        if (r.target == vir::Target::X8664linux)
            return 0;
        return 1;
    }
    /* the pair's two words */
    Place pair_word(const Address &x, uint32_t word);
    Value member_function_test(SemanticIndex index);
    Value member_function_equality(const SemanticNode &n);
    Value member_function_call(const SemanticNode &n,
                               Optional<const Address &> into);
    /* what a reference refers to: false for a type that is none */
    bool referee_of(QualifiedType t, QualifiedType &to) const;
    /* a scalar, or a reference passed as its address */
    bool piece_of(QualifiedType t, Scalar &s) const;
    uint32_t align_of(QualifiedType t) const;
    QualifiedType sole_member(QualifiedType t) const;
    /* the scalars of a class at base, its bases and members flattened */
    bool fields_of(QualifiedType t, uint64_t base,
                   OwnedArray<Field> &out) const;
    bool argument_of(QualifiedType t, bool result, Argument &out) const;
    /* with_this: a non-static member function's, its object's address
       first; the arguments' passing in parameters (this not among them) */
    bool signature_of(QualifiedType function_type, bool with_this,
                      Signature &signature, Argument &result, bool &returns,
                      OwnedArray<Argument> &parameters,
                      bool with_vtt = false) const;
    /* why argument_of refuses type t */
    const char *passing_reason(QualifiedType t) const;
    /* why the last signature_of failed */
    mutable const char *signature_reason = "";
    /* a temporary object of type t: its address */
    Address temporary_object(QualifiedType t);
    /* the bytes a trivial copy of a t copies */
    uint64_t copy_size(QualifiedType t) const;
    /* the case and default labels of a switch's statement, not those of a
       switch nested in it */
    void collect_cases(SemanticIndex statement);
    bool has_label(SemanticIndex statement) const;
    bool switch_statement(const SemanticNode &n);
    bool switch_dispatch(Value v, Scalar s, Label fallback, uint32_t first,
                         uint32_t last);
    /* an if or switch statement after its init-statement */
    bool selection(const SemanticNode &n);
    /* whether block's own declarations (not a nested block's) declare e */
    bool declares(SemanticIndex block, EntityIndex e) const;
    bool add_local(Optional<sema::Declared> e, QualifiedType t, Local &l);
    /* -g: tell the debugger local l of the function's own body is at its
       slot */
    void describe(const Local &l);
    /* -g: an event for the debug records (NamedBlocks::debug_events) */
    void debug_event(uint32_t kind, uint32_t payload);
    SemanticIndex debug_body; /* the function's body block: no scope */
    /* ... or, at -O0, of one whose address a parameter passed */
    void describe_indirect(EntityIndex e, Value address);
    /* whether a constructor's initializations construct an object with a
       destructor */
    /* the object of type t at x initialized by node init */
    bool vector_convert(const Address &x, QualifiedType t,
                        const SemanticNode &n);
    Value dynamic_cast_pointer(const SemanticNode &n);
    Value dynamic_cast_reference(const SemanticNode &n);
    bool bind_aggregate_this(const SemanticNode &n);
    bool vector_literal(const Address &x, QualifiedType element, NodeList items,
                        uint32_t count);
    bool initialize_list(const Address &x, QualifiedType t,
                         const SemanticNode &n);
    bool initialize(const Address &x, QualifiedType t, SemanticIndex init);
    bool bit_field_place(sema::Field m, const Address &x, Scalar s,
                         bool is_volatile, Place &p);
    void volatile_unit(sema::Field m, Scalar s, uint64_t &start,
                       uint64_t &bytes) const;
    bool constant_table_pointer(const Address &x, sema::Class k,
                                sema::Class complete, uint64_t offset);
    bool construct(const SemanticNode &n, Value object, Value vtt = {});
    bool destroy(Value object, sema::Function destructor, Value vtt = {});
    bool is_noreturn_call_statement(SemanticIndex index);
    /* the destructor calls of cleanups[mark ..], last first; pop: and
       forget them */
    bool leave(uint32_t mark, bool pop);
    /* a call of a special member or a function by symbol */
    /* into: where a class result goes (0: a temporary) */
    /* -Wpsabi: the types of a call's arguments (the declared parameters and
       those through an ellipsis) and of its result */
    void psabi_calls(SymbolIndex callee, TokenIndex at,
                     QualifiedType function_type, NodeList arguments)
    {
        for (SemanticIndex argument : arguments)
            r.unit.psabi_call({.index = r.symbol}, callee, at,
                              node(argument).type, false);
        r.unit.psabi_call({.index = r.symbol}, callee, at,
                          record(function_type).operand, true);
        if (callee)
            r.unit.psabi_reference({.index = r.symbol}, callee);
    }
    Value call_symbol(Value callee, QualifiedType function_type,
                      bool non_throwing, Value object, NodeList items,
                      Optional<const Address &> into = {}, Value vtt = {});
    /* [class.cdtor]: a constructor's or destructor's object (its `this`)
       and the VTT a base object variant was given */
    Optional<sema::Declared> structor_this;
    /* a member function's this, loaded once from its slot after the parameters are
       stored, as clang's -O0 (this1 = load this.addr): every read of this is that value
       (it cannot change, [expr.prim.this]/2: a prvalue) */
    Optional<sema::Declared> this_entity;
    Value this_value;
    Value vtt_parameter;
    /* [ext:clang_musttail] the objects the caller made for the parameters
       this function takes by the address of a copy (Windows x64), by
       parameter, where a musttail call puts its own: the callee finds them
       where it is told, as clang's */
    OwnedArray<Value> memory_parameters;
    bool at_this(SemanticIndex n) const;
    /* the VTT argument of the construction or destruction of the object at
       n, none if it takes none */
    Value subobject_vtt(SemanticIndex index);
    /* whether a statement is not this variant's: a virtual base's belongs
       to the complete object variants alone */
    bool of_other_variant(const SemanticNode &n) const;
    bool complete_destructor(const SemanticNode &body);
    /* object moved to its virtual base v by the vbase offset the virtual
       table of class k has */
    Value vbase_adjusted(Value object, sema::Class k, sema::Class v);
    /* a class argument's group values: its pieces, or the address of its
       bytes or of the temporary */
    bool class_argument(const Argument &p, SemanticIndex item,
                        OwnedArray<Value> &out);
    bool argument(const Argument &p, SemanticIndex item,
                  OwnedArray<Value> &out);
    bool tail_possible(QualifiedType function_type, const Argument &result,
                       bool returns, const OwnedArray<Argument> &parameters,
                       bool non_throwing, NodeList items, bool with_this,
                       bool vtt);
    bool arguments_in_registers(const OwnedArray<Argument> &parameters,
                                bool with_this, bool vtt) const;
    Value virtual_callee(Value object, int64_t slot);
    /* a class prvalue materialized ([class.temporary]/2) */
    bool materialize(SemanticIndex index, Address &x);

    /* statements */
    bool statement(SemanticIndex index);
    bool declaration(const SemanticNode &n);
    bool declared_variable(const SemanticNode &n);
    bool attribute_cleanup(sema::Variable variable, sema::Function function);
    bool guarded_static(const SemanticNode &n);
    /* [class.temporary]/6 of the static being initialized: its guard (none
       elsewhere), the symbols taken, the initializer whose bindings extend,
       and what extends */
    Optional<const StaticGuard &> static_context;
    uint32_t static_taken = 0;
    SemanticIndex static_root;
    OwnedArray<SemanticIndex> static_bindings;
    void static_extensions(SemanticIndex index);
    SemanticIndex static_backing_literal(SemanticIndex init) const;
    void collect_static_literals(SemanticIndex init);
    Value next_static_temporary(uint32_t &destroyer, SemanticIndex n,
                                bool backing);
    Optional<sema::Variable> static_variable;
    Value static_bound(SemanticIndex bound);
    bool static_reference(SemanticIndex init, Value object);
    /* the characters of an asm's string-literal, 0-terminated; false: more
       than room */
    /* a call of e is an instruction, not a call (x86-64's _mm_pause and
       kin, declared and never defined) */
    bool instruction_call(sema::Function e, uint32_t arguments) const
    {
        const Entity &f = a.entity_table[e];
        if (!f.c_language_linkage || f.defined || !f.name)
            return false;
        size_t length = 0;
        const char *name = a.identifier_text(f.name, &length);
        /* (another number of parameters: the program's own function) */
        return cc::ast_builder_x86_header_params(name, length) ==
               static_cast<int>(arguments);
    }
    bool asm_string(TokenIndex at, char *out, size_t room) const
    {
        OwnedBuffer text;
        a.string_literal_value(at, text);
        if (text.size() >= room)
            return false;
        memcpy(out, text.data(), text.size());
        out[text.size()] = 0;
        return true;
    }
    void register_destructor(const StaticGuard &g, uint32_t destroyer,
                             Value object);
    /* the compound literals that are the initializer_list arrays of a
       static's initializer (a list of lists has several), each made once
       where it is met */
    OwnedArray<SemanticIndex> static_literals;
    bool static_object(sema::Variable variable, SemanticIndex init,
                       const StaticGuard &g, Value object, Value aborted,
                       bool constant, Optional<sema::Function> destructor,
                       Scalar s);
    bool thread_static(const SemanticNode &n, const StaticGuard &g,
                       uint32_t object_symbol, bool constant,
                       Optional<sema::Function> destructor, Scalar s);
    /* the address of this thread's object of variable e */
    bool thread_object(sema::Variable e, Value &at, bool &wrapped);
    bool condition(SemanticIndex index, Label if_true, Label if_false);
    bool logical_condition(SemanticIndex index, Label if_true, Label if_false);
    bool branch_on(SemanticIndex index, Label if_true, Label if_false);

    /* expressions */
    Value value(SemanticIndex index);
    Value virtual_base_pointer(const SemanticNode &n);
    bool place(SemanticIndex index, Place &p);
    bool address_of(SemanticIndex index, Address &x);
    bool member(const SemanticNode &n, Address &x);
    bool subscript(const SemanticNode &n, Address &x);
    /* the address a reference is bound to ([dcl.init.ref]) */
    Value reference(SemanticIndex index);
    Value pointer_arithmetic(const SemanticNode &n, Scalar left, Scalar right);
    /* p plus count elements of the type pointer type t points to */
    Value advance(Value p, QualifiedType t, Value count, Scalar count_scalar,
                  bool subtract);
    bool discard(SemanticIndex index);
    /* [class.cdtor]/4: a constructor's or destructor's stores of its
       class's virtual table pointers */
    bool vtable_pointer_stores(const SemanticNode &n);
    Value conversion(const SemanticNode &n);
    bool object_bytes(SemanticIndex index, Address &x);
    Value binary(const SemanticNode &n);
    Value logical(const SemanticNode &n);
    Value conditional(const SemanticNode &n);
    bool holds_bit_field(SemanticIndex index) const;
    Value conditional_read(SemanticIndex index);
    Value virtual_call(const SemanticNode &n, Optional<const Address &> into);
    Value call(const SemanticNode &n, Optional<const Address &> into = {});
    Value builtin(const SemanticNode &n, TokenIndex name,
                  Optional<const Address &> into, bool &handled);
    Value floating_builtin(const SemanticNode &n, Name name, bool &handled);
    Value sync_builtin(const SemanticNode &n, Name name, bool &handled);
    Value wide_class_test(const SemanticNode &n, WideClass test_for,
                          bool &handled);
    Value wide_class_of(const Address &x, Wide w, WideClass test_for,
                        Scalar to);
    Value signaling_test(const SemanticNode &n, bool &handled);
    Value wide_count(const SemanticNode &n, Name name, bool &handled);
    Value target_builtin(const SemanticNode &n, Name name, bool &handled);
    Value coroutine_builtin(const SemanticNode &n, Name name);
    /* the ramp's part, in build(): the frame, then the promise, the return
       object, the initial suspend point and the return */
    bool local_footprint(Optional<sema::Declared> e, QualifiedType t,
                         uint64_t &size, uint32_t &align, bool &object,
                         Scalar &s);
    bool coroutine_copy_parameter(EntityIndex e);
    bool coroutine_ramp_open();
    bool coroutine_ramp_body();
    bool coroutine_layout(const SemanticAnalysis::CoroutineRecord &rec);
    bool coroutine_entry_locals(const SemanticNode &body);
    bool coroutine_find(SemanticAnalysis::CoroutineRecord &rec);
    /* an await expression: up to the point where the coroutine goes on, the
       awaited value (its await_resume call) is then the expression's */
    bool await_begin(const SemanticNode &n);
    /* a value computed before an await expression of the same full
       expression is held in the frame across the suspension: whether the
       expression has one, and the value put there and read back after */
    /* a coroutine ramp's allocation call: the frame's size, which its first
       argument takes in place of the placeholder */
    Value first_argument_override;
    void begin_coroutine_try();
    bool end_coroutine_try(const SemanticAnalysis::CoroutineRecord &rec);
    bool contains_await(SemanticIndex index) const;
    Address await_spill(Value v, Scalar s);
    Value await_reload(const Address &at, Scalar s);
    bool await_suspend_call(SemanticIndex suspend, Label suspended,
                            Label resume_now, bool resume_function);
    bool coroutine_return(const SemanticNode &n);
    bool coroutine_final_suspend(const SemanticAnalysis::CoroutineRecord &rec);
    Value coroutine_symbol_address(const char *name);
    /* the frame of the coroutine being built (the ramp's or the resume
       function's), the promise in it, the state's slot, the label of each
       suspend point's resumption (state 0: the initial one) and of the final
       suspend point's sequence */
    Value coroutine_frame;
    Value promise_address;
    Value state_address;
    bool in_coroutine = false;
    OwnedArray<Label> resume_labels;
    Label final_label;
    Value clear_padding(const SemanticNode &n);
    bool object_bits(QualifiedType t, uint64_t base,
                     OwnedArray<uint8_t> &bits) const;
    /* an operand of an atomic access of size bytes, as the integer of its
       bits */
    Value atomic_bits(SemanticIndex item, QualifiedType held, uint32_t size);
    /* builtin()'s families; name: the spelling, after __builtin_ */
    Value overflow_builtin(const SemanticNode &n, Name name, bool &handled);
    Value int128_overflow(NodeList items, ::codegen::gen::Binary o,
                          bool is_signed);
    Value subscript_index(SemanticIndex node_index);
    struct Signed {
        Value value;
        bool is_signed = false;
    };
    Value mixed_overflow(::codegen::gen::Binary o, Signed x, Signed y,
                         ::codegen::gen::Scalar to, Value &stored);
    Value bit_builtin(const SemanticNode &n, Name name, bool &handled);
    Value bit_operation(Name name, Name what, Value v, Value fallback,
                        uint32_t count, Scalar from, Scalar to);
    Value cpu_builtin(const SemanticNode &n, Name name);
    Value population(Value x);
    Value count_zeros(vir::Op bit, Value y);
    /* the type an atomic builtin's object holds, and an operand of it,
       which analysis leaves of its own type */
    QualifiedType atomic_held(SemanticIndex pointer) const;
    Value atomic_operand(SemanticIndex item, Scalar to);
    Value atomic_extremum(const Place &p, Value operand, bool larger,
                          Scalar held, Value &stored);
    Value atomic_builtin(const SemanticNode &n, Name name,
                         Optional<const Address &> into, bool &handled);
    bool va_list_record(QualifiedType t) const;
    bool apple_long_double(QualifiedType t) const
    {
        const Type &k = record(t);
        return r.target == vir::Target::A64Darwin &&
               k.kind == Type::Kind::Fundamental &&
               k.fundamental == FundamentalType::LongDouble;
    }
    bool apple_va_list(QualifiedType t) const
    {
        const Type &k = record(t);
        return r.target == vir::Target::A64Darwin &&
               k.kind == Type::Kind::Fundamental &&
               k.fundamental == FundamentalType::BuiltinVaList;
    }
    /* whether index reads a member of a constexpr object of static storage
       duration */
    bool constexpr_member_read(SemanticIndex index) const;
    SemanticIndex folded_wide(SemanticIndex object) const;
    /* a condition on such a read that the C lowering folds, as clang does,
       dropping an internal object (elsewhere the object is kept) */
    bool folded_comparison(SemanticIndex index, uint64_t &folded) const;
    /* [ext:gnu_complex] _Complex float or double */
    bool complex(QualifiedType t) const;
    bool complex_initialize(const Address &x, QualifiedType t,
                            SemanticIndex init, bool &handled);
    bool complex_wide_initialize(const Address &x, QualifiedType t,
                                 SemanticIndex init, bool &handled);
    /* x = n's two complex operands of type t added, subtracted (part by
       part), multiplied or divided (Annex G's __mul?c3 and __div?c3) */
    bool complex_binary(const Address &x, QualifiedType t,
                        const SemanticNode &n);
    /* [ext:clang_atomic] _Atomic of a scalar of 4 or 8 bytes, held as s */
    bool atomic_of(QualifiedType t, Scalar &s) const;
    /* the integer of an atomic's bits, and back */
    Value atomic_bits(Value v, Scalar s);
    Value atomic_value(Value v, Scalar s);
    Value atomic_increment(const SemanticNode &n, Place &p);
    bool atomic_assignment(const SemanticNode &n, Place &p);
    bool atomic_update(const Place &raw, Scalar s, Scalar computed,
                       PreprocessingOpOrPunc op, Value v);
    Value va_list_address(SemanticIndex index);
    bool va_argument(const SemanticNode &n, Address &x);
    Value op(Binary o, Value x, Value y)
    {
        return b->binary(o, x, y, false, false);
    }
    Value word(uint64_t value)
    {
        return b->integer(vir::Type::I64, static_cast<int64_t>(value));
    }
    Value increment(const SemanticNode &n, Place &p);
    bool assignment(const SemanticNode &n, Place &p);
    Value arithmetic(PreprocessingOpOrPunc op, Value x, Value y, Scalar s);
    Value truth(Value v, Scalar s);
    /* a scalar s of the value the analysis evaluated (its encoding of
       SemanticNode::value) */
    Value constant(Scalar s, uint64_t value);
    Value temporary(Scalar s, Label &done, Place &slot);
    bool return_void();
    /* the return instruction of a function without a result */
    void leave_void();
    Value new_object(const SemanticNode &n);
    bool delete_object(const SemanticNode &n);
    bool delete_array(const SemanticNode &n);
    Value new_array(const SemanticNode &n);
    bool new_elements(const SemanticNode &n, QualifiedType element, Value first,
                      Value count);
    Value array_size(const SemanticNode &n);
    /* the loop's head and exit around a body run for index 0 .. count - 1,
       or last first; body(address of the element) */
    template <class Body>
    bool each_element(Value first, Value count, uint64_t size, bool reverse,
                      Body body)
    {
        Place left = {
            .address = b->slot(8, 8), .scalar = Scalar::I64, .align = 8};
        b->store(left, word(0));
        Label head = b->label(), enter = b->label(), end = b->label();
        b->place(head);
        b->branch_if(b->compare(Compare::Ne, b->load(left), count, false),
                     enter, end);
        b->place(enter);
        Value i = b->load(left);
        if (reverse)
            i = op(Binary::Sub, op(Binary::Sub, count, i), word(1));
        Counted repeated(branches);
        if (!body(b->offset(first, op(Binary::Mul, i, word(size)))))
            return false;
        b->store(left, op(Binary::Add, b->load(left), word(1)));
        b->branch(head);
        b->place(end);
        return true;
    }
    bool return_object(SemanticIndex operand);
    bool return_named();
};

/* a builtin that is a call of the C library's function of that name: the
   name, else "" */
inline const char *library_builtin(const Name &whole)
{
    /* the C library's functions a builtin of that name calls (clang's
       libm builtins with no instruction of their own), each also with the
       suffixes f and l */
    static constexpr auto names = std::to_array<const char *>(
        {"ldexp",  "ldexpf", "ldexpl", "frexp", "frexpf", "frexpl", "sin",
         "sinf",   "sinl",   "cos",    "cosf",  "cosl",   "tan",    "tanf",
         "tanl",   "asin",   "asinf",  "asinl", "acos",   "acosf",  "acosl",
         "atan",   "atanf",  "atanl",  "atan2", "atan2f", "atan2l", "sinh",
         "sinhf",  "sinhl",  "cosh",   "coshf", "coshl",  "tanh",   "tanhf",
         "tanhl",  "exp",    "expf",   "expl",  "exp2",   "exp2f",  "exp2l",
         "log",    "logf",   "logl",   "log2",  "log2f",  "log2l",  "log10",
         "log10f", "log10l", "pow",    "powf",  "powl",   "cbrt"});
    static constexpr auto more = std::to_array<const char *>(
        {"cbrtf",   "cbrtl",         "hypot",         "hypotf",  "hypotl",
         "expm1",   "expm1f",        "expm1l",        "log1p",   "log1pf",
         "log1pl",  "fmod",          "fmodf",         "fmodl",   "nanl",
         "nansl",   "fmaximum_numl", "fminimum_numl", "cabsl",   "cargl",
         "cacosl",  "cacoshl",       "casinl",        "casinhl", "catanl",
         "catanhl", "ccosl",         "ccoshl",        "cexpl",   "clogl",
         "cpowl",   "cprojl",        "csinl",         "csinhl",  "csqrtl",
         "ctanl",   "ctanhl"});
    static constexpr auto math = std::to_array<const char *>(
        {"floor",       "floorf",      "floorl",     "ceil",       "ceilf",
         "ceill",       "trunc",       "truncf",     "truncl",     "round",
         "roundf",      "roundl",      "roundeven",  "roundevenf", "roundevenl",
         "rint",        "rintf",       "rintl",      "nearbyint",  "nearbyintf",
         "nearbyintl",  "sqrt",        "sqrtf",      "sqrtl",      "fma",
         "fmaf",        "fmal",        "fmin",       "fminf",      "fminl",
         "fmax",        "fmaxf",       "fmaxl",      "fdim",       "fdimf",
         "fdiml",       "erf",         "erff",       "erfl",       "erfc",
         "erfcf",       "erfcl",       "lgamma",     "lgammaf",    "lgammal",
         "tgamma",      "tgammaf",     "tgammal",    "logb",       "logbf",
         "logbl",       "scalbn",      "scalbnf",    "scalbnl",    "scalbln",
         "scalblnf",    "scalblnl",    "remainder",  "remainderf", "remainderl",
         "remquo",      "remquof",     "remquol",    "modf",       "modff",
         "modfl",       "nextafter",   "nextafterf", "nextafterl", "nexttoward",
         "nexttowardf", "nexttowardl", "exp10",      "exp10f",     "exp10l",
         "asinhl",      "acoshl",      "atanhl",     "copysignl"});
    if (!whole.starts_with("__builtin_"))
        return "";
    for (const char *name : math)
        if (whole.from(10) == name)
            return name;
    for (const char *name : names)
        if (whole.from(10) == name)
            return name;
    for (const char *name : more)
        if (whole.from(10) == name)
            return name;
    return "";
}

/* the binary128 value rounded up to an integer (an unsigned literal: not
   negative) */
inline common::F128U ceiling(common::F128U q)
{
    int exponent = static_cast<int>(q >> 112) - 16383;
    if (!q || exponent >= 112)
        return q;
    if (exponent < 0)
        return static_cast<common::F128U>(16383) << 112;
    common::F128U fraction =
        (static_cast<common::F128U>(1) << (112 - exponent)) - 1;
    if (q & fraction)
        q = (q | fraction) + 1;
    return q;
}

/* the largest power of two dividing both an alignment and an offset */
inline uint32_t align_at(uint32_t align, uint64_t offset)
{
    while (align > 1 && offset % align)
        align /= 2;
    return align;
}

/* [expr.ass]/6: the operator of E1 op= E2 */
inline bool compound_operator(PreprocessingOpOrPunc op,
                              PreprocessingOpOrPunc &base)
{
    switch (op) {
    case PreprocessingOpOrPunc::PlusEqual:
        base = PreprocessingOpOrPunc::Plus;
        return true;
    case PreprocessingOpOrPunc::MinusEqual:
        base = PreprocessingOpOrPunc::Minus;
        return true;
    case PreprocessingOpOrPunc::StarEqual:
        base = PreprocessingOpOrPunc::Star;
        return true;
    case PreprocessingOpOrPunc::SlashEqual:
        base = PreprocessingOpOrPunc::Slash;
        return true;
    case PreprocessingOpOrPunc::PercentEqual:
        base = PreprocessingOpOrPunc::Percent;
        return true;
    case PreprocessingOpOrPunc::AmpersandEqual:
        base = PreprocessingOpOrPunc::Ampersand;
        return true;
    case PreprocessingOpOrPunc::BarEqual:
        base = PreprocessingOpOrPunc::Bar;
        return true;
    case PreprocessingOpOrPunc::CaretEqual:
        base = PreprocessingOpOrPunc::Caret;
        return true;
    case PreprocessingOpOrPunc::LessLessEqual:
        base = PreprocessingOpOrPunc::LessLess;
        return true;
    case PreprocessingOpOrPunc::GreaterGreaterEqual:
        base = PreprocessingOpOrPunc::GreaterGreater;
        return true;
    default:
        return false;
    }
}

/* the unsigned integer an atomic access of size bytes is made as */
inline ::codegen::gen::Scalar atomic_scalar(uint32_t size)
{
    using ::codegen::gen::Scalar;
    if (size == 1)
        return Scalar::U8;
    if (size == 2)
        return Scalar::U16;
    if (size == 4)
        return Scalar::U32;
    return Scalar::U64;
}

/* the descriptor kinds of SPEC-vir.md 8.6 (codegen-internal.h's
   A64AsmOperand*), and a descriptor (builder.h's vir_asm_descriptor) */
enum class AsmKind : uint8_t {
    Register = 0,
    Immediate = 1,
    Memory = 2,
    Zero = 3,
    VectorRegister = 4,
    OutputSlot = 5,
};
constexpr uint32_t asm_in_out = 1U << 24;
/* (VirRegisterNone) */
constexpr uint32_t no_register = 0xff;

struct AsmOperand {
    AsmKind kind = AsmKind::Register;
    bool output = false, in_out = false;
    /* arm64's "x" and "y": v0-v7 */
    bool low = false;
    uint32_t reg = no_register;
    /* more descriptor bits (gen.h's asm_stand_in_bits) */
    uint32_t bits = 0;
    /* a matching constraint's output, -1 none */
    int tied = -1;
    Value value;
    Place place;
    Scalar scalar = Scalar::I64;
    /* a whole vector, type its lanes' */
    bool whole = false;
    vir::Type type = vir::Type::Void;
    /* asm goto: the slot the register goes through, and its register */
    Value slot;
    uint32_t slot_reg = no_register;
};

/* [ext:gnu_vector_size] the VIR type a 16-byte vector of element has */
inline vir::Type asm_lanes(Scalar element)
{
    uint32_t lane = ::codegen::gen::scalar_size(element);
    if (::codegen::gen::scalar_is_float(element)) {
        if (lane == 4)
            return vir::Type::F32x4;
        return vir::Type::F64x2;
    }
    switch (lane) {
    case 2:
        return vir::Type::I16x8;
    case 4:
        return vir::Type::I32x4;
    default:
        return vir::Type::I64x2;
    }
}

} // namespace cplusplus::codegen::virbuild
