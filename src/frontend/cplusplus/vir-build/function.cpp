/*
 * function.cpp: a function of scalars built as VIR from the semantic tree
 * (codegen.h; doc/PLAN-cxx-vir.md CV2).  Values are prvalues, places are
 * glvalues ([basic.lval]/1); every object is a slot, which VIR's `promote`
 * makes SSA at -O1 and up.
 */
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

namespace cplusplus::codegen
{
namespace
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
    EntityIndex entity;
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
    EntityIndex destructor;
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

bool is_int128(Wide w)
{
    return w == Wide::Signed128 || w == Wide::Unsigned128;
}

/* AAPCS64 and SysV x86-64 3.2.3: __int128 in two general registers (an
   even pair, AAPCS64 C.8), binary128 in one vector register, x87 long
   double in memory (a result in st(0)), a half in a floating register */
QualifiedType unqualified(QualifiedType t);

Passing passing_of(Wide w, bool x64, bool result, bool microsoft = false)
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

bool comparison_of(PreprocessingOpOrPunc op, Compare &c)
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
    /* the guard of static variable e: the unit's dynamic initialization has
       its own */
    bool guard_of(EntityIndex e, StaticGuard *out)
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
        uint32_t id;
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
    EntityIndex call_site_function;
    class CallSite
    {
      public:
        CallSite(Emitter &e, const SemanticNode &n)
            : emitter(e), outer_at(e.call_site_at),
              outer_function(e.call_site_function)
        {
            if (n.kind == SemanticNode::Kind::DefaultArgument && !outer_at) {
                e.call_site_at = n.at;
                e.call_site_function = n.entity_b();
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
        EntityIndex outer_function;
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
    bool asm_register_operand(SemanticIndex index, AsmOperand &made);
    bool jump_allowed();
    bool variable_array(EntityIndex e, QualifiedType t);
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
              outer_branches(e.branches)
        {
            e.full_expression = true;
            e.branches = 0;
        }
        FullExpression(const FullExpression &) = delete;
        FullExpression &operator=(const FullExpression &) = delete;
        ~FullExpression()
        {
            emitter.full_expression = outer;
            emitter.branches = outer_branches;
            if (emitter.cleanups.size() > mark)
                emitter.cleanups.resize(mark);
        }
        bool end()
        {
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
    };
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
    bool flexible_member(EntityIndex member) const;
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
    EntityIndex list_complete;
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
    bool inline_call(const SemanticNode &n, EntityIndex e,
                     Optional<const Address &> into, Value &out);
    bool inline_return(const SemanticNode &n);
    /* [class.copy.elision]/1.1 (clang's NRVO): the variable every return
       statement returns, built in the result object (named_object: the
       caller's, or the slot its pieces are returned from) */
    EntityIndex named_return;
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
        uint32_t normal;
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
    EntityIndex named_destructor;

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
    bool add_local(EntityIndex e, QualifiedType t, Local &l);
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
    bool bit_field_place(EntityIndex m, const Address &x, Scalar s,
                         bool is_volatile, Place &p);
    void volatile_unit(EntityIndex m, Scalar s, uint64_t &start,
                       uint64_t &bytes) const;
    bool constant_table_pointer(const Address &x, EntityIndex k,
                                EntityIndex complete, uint64_t offset);
    bool construct(const SemanticNode &n, Value object, Value vtt = {});
    bool destroy(Value object, EntityIndex destructor, Value vtt = {});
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
    EntityIndex structor_this;
    /* a member function's this, loaded once from its slot after the parameters are
       stored, as clang's -O0 (this1 = load this.addr): every read of this is that value
       (it cannot change, [expr.prim.this]/2: a prvalue) */
    EntityIndex this_entity;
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
    Value vbase_adjusted(Value object, EntityIndex k, EntityIndex v);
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
    bool attribute_cleanup(EntityIndex variable, EntityIndex function);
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
    EntityIndex static_variable;
    Value static_bound(SemanticIndex bound);
    bool static_reference(SemanticIndex init, Value object);
    /* the characters of an asm's string-literal, 0-terminated; false: more
       than room */
    /* a call of e is an instruction, not a call (x86-64's _mm_pause and
       kin, declared and never defined) */
    bool instruction_call(EntityIndex e, uint32_t arguments) const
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
    bool static_object(EntityIndex variable, SemanticIndex init,
                       const StaticGuard &g, Value object, Value aborted,
                       bool constant, EntityIndex destructor, Scalar s);
    bool thread_static(const SemanticNode &n, const StaticGuard &g,
                       uint32_t object_symbol, bool constant,
                       EntityIndex destructor, Scalar s);
    /* the address of this thread's object of variable e */
    bool thread_object(EntityIndex e, Value &at, bool &wrapped);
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
    Value signaling_test(const SemanticNode &n, bool &handled);
    Value wide_count(const SemanticNode &n, Name name, bool &handled);
    Value target_builtin(const SemanticNode &n, Name name, bool &handled);
    Value coroutine_builtin(const SemanticNode &n, Name name);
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

/* the largest power of two dividing both an alignment and an offset */
static uint32_t align_at(uint32_t align, uint64_t offset)
{
    while (align > 1 && offset % align)
        align /= 2;
    return align;
}

/* [expr.ass]/6: the operator of E1 op= E2 */
static bool compound_operator(PreprocessingOpOrPunc op,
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

bool Emitter::data_member_pointer(QualifiedType t) const
{
    const Type &k = record(t);
    return k.kind == Type::Kind::PointerToMember &&
           record(k.operand).kind != Type::Kind::Function;
}

/* [abi:data-member-pointers] where the pointers to data members of an object
   of type t at offset base are: each is null (-1), not zero bytes.  False for
   a class with virtual bases */
bool Emitter::null_member_pointers(QualifiedType t, uint64_t base,
                                   OwnedArray<NullMemberPointer> &offsets) const
{
    if (!a.holds_data_member_pointer(t))
        return true;
    const Type &k = record(t);
    if (k.kind == Type::Kind::Array) {
        uint64_t element = a.size_of_type(k.operand);
        uint64_t count = 0;
        if (element)
            count = a.size_of_type(t) / element;
        for (uint64_t i = 0; i < count; i++)
            if (!null_member_pointers(k.operand, base + i * element, offsets))
                return false;
        return true;
    }
    if (data_member_pointer(t)) {
        uint64_t size = a.size_of_type(t);
        if (size != 4 && size != 8)
            return false;
        offsets.append({.offset = base, .size = size});
        return true;
    }
    if (k.kind != Type::Kind::ClassType)
        return false;
    const Entity &c = a.entity_table[k.entity];
    /* (a union's members overlap: only its first is active, and a -1 would be written over it) */
    if (c.details().virtual_base_count || c.union_)
        return false;
    for (sema::Base bi : a.bases_of(c)) {
        const Entity &base_class = a.entity_table[bi];
        if (!null_member_pointers(base_class.type,
                                  base + base_class.details().offset, offsets))
            return false;
    }
    for (sema::Field m : a.members_of(c)) {
        const Entity &member = a.entity_table[m];
        if (member.base_subobject)
            continue;
        if (!null_member_pointers(member.type, base + member.details().offset,
                                  offsets))
            return false;
    }
    return true;
}

bool Emitter::member_function_pointer(QualifiedType t) const
{
    const Type &k = record(t);
    return k.kind == Type::Kind::PointerToMember &&
           record(k.operand).kind == Type::Kind::Function;
}

bool Emitter::in_memory(QualifiedType t) const
{
    return record(t).kind == Type::Kind::ClassType ||
           member_function_pointer(t) || vector(t) || wide(t) ||
           va_list_record(t) || complex(t) || bool_vector(t) ||
           half_vector(t) || volatile_wide(t);
}

/* [ext:clang_ext_vector_type] packed bits, here up to 64 lanes */
bool Emitter::bool_vector(QualifiedType t) const
{
    const Type &k = record(t);
    Scalar element = Scalar::I64;
    return is_vector_kind(k.kind) && !t.cv().has(cv_volatile) &&
           scalar_of(k.operand, element) && element == Scalar::Bool &&
           k.bound <= 64;
}

/* a vector of halves: no operations on its lanes, only its bytes */
bool Emitter::half_vector(QualifiedType t) const
{
    const Type &k = record(t);
    if (!is_vector_kind(k.kind) || t.cv().has(cv_volatile))
        return false;
    Wide element = wide_kind(k.operand);
    return element == Wide::Half || element == Wide::Bfloat;
}

QualifiedType unqualified(QualifiedType t)
{
    return QualifiedType::make(t.unqualified(), Qualifiers::from_raw(0));
}

bool Emitter::volatile_wide(QualifiedType t) const
{
    return t.cv().has(cv_volatile) && wide_kind(unqualified(t)) != Wide::None;
}

/* each word accessed once, as volatile ([dcl.type.cv]/5) */
void Emitter::volatile_copy(const Address &to, const Address &from,
                            uint64_t size)
{
    Scalar word = Scalar::U64;
    uint32_t bytes = 8;
    if (size == 2) {
        word = Scalar::U16;
        bytes = 2;
    }
    for (uint64_t at = 0; at < size; at += bytes) {
        auto offset = static_cast<int64_t>(at);
        Value v = b->load({.address = b->offset(from.at, offset),
                           .scalar = word,
                           .align = align_at(from.align, at),
                           .is_volatile = true});
        b->store({.address = b->offset(to.at, offset),
                  .scalar = word,
                  .align = align_at(to.align, at),
                  .is_volatile = true},
                 v);
    }
}

/* a class that is one half and nothing else: passed as the half */
bool Emitter::lone_half(QualifiedType t) const
{
    const Type &k = record(t);
    if (k.kind != Type::Kind::ClassType || a.size_of_type(t) != 2)
        return false;
    const Entity &c = a.entity_table[k.entity];
    uint32_t members = 0;
    bool half = false;
    for (sema::Field m : a.members_of(c)) {
        const Entity &member = a.entity_table[m];
        if (member.kind != Entity::Kind::Variable || member.base_subobject)
            continue;
        members++;
        Wide w = wide_kind(member.type);
        half = w == Wide::Half || w == Wide::Bfloat || lone_half(member.type);
    }
    return members == 1 && half && a.bases_of(c).empty();
}

/* AAPCS64 C.8: a member (not the class's own alignment-specifier) aligned
   to 16 starts the argument at an even register */
bool Emitter::needs_even_pair(QualifiedType t) const
{
    const Type &k = record(t);
    if (k.kind == Type::Kind::Array)
        return needs_even_pair(k.operand);
    if (k.kind != Type::Kind::ClassType)
        return false;
    const Entity &c = a.entity_table[k.entity];
    for (sema::Base bi : a.bases_of(c))
        if (a.alignment_of_type(a.entity_table[bi].type) >= 16)
            return true;
    for (sema::Field m : a.members_of(c)) {
        const Entity &member = a.entity_table[m];
        if (member.kind != Entity::Kind::Variable || member.base_subobject)
            continue;
        if (member.details().alignment >= 16 ||
            a.alignment_of_type(member.type) >= 16)
            return true;
    }
    return false;
}

/* the initializer a read of object, a constexpr variable of internal
   linkage and a wide type, is made from, as clang folds it and drops the
   variable; 0: none */
SemanticIndex Emitter::folded_wide(SemanticIndex object) const
{
    const SemanticNode &n = node(object);
    if (n.kind != SemanticNode::Kind::Entity)
        return {};
    const Entity &x = a.entity_table[n.entity_a()];
    if (x.kind != Entity::Kind::Variable || x.automatic || !x.constexpr_ ||
        x.linkage_of_name == Entity::Linkage::External ||
        x.type.cv().has(cv_volatile) || !wide(unqualified(x.type)) ||
        !x.definition || node(x.definition).category != ValueCategory::Prvalue)
        return {};
    return x.definition;
}

bool Emitter::constexpr_member_read(SemanticIndex index) const
{
    while (node(index).kind == SemanticNode::Kind::Conversion)
        index = node(index).as<SemanticNode::Kind::Conversion>().operand();
    SemanticIndex base = index;
    while (node(base).kind == SemanticNode::Kind::Member)
        base = node(base).as<SemanticNode::Kind::Member>().object();
    if (base == index || node(base).kind != SemanticNode::Kind::Entity)
        return false;
    const Entity &x = a.entity_table[node(base).entity_a()];
    return x.kind == Entity::Kind::Variable && !x.automatic && x.constexpr_ &&
           !x.type.cv().has(cv_volatile);
}

bool Emitter::folded_comparison(SemanticIndex index, uint64_t &folded) const
{
    const SemanticNode &n = node(index);
    Scalar s = Scalar::I64;
    if (n.kind != SemanticNode::Kind::Binary || !scalar_of(n.type, s) ||
        ::codegen::gen::scalar_is_float(s) || s == Scalar::Ptr)
        return false;
    /* the branch replaces both operands: neither may do anything
       ([expr.comma]/1: `x.m == (++y, 1)` increments y) */
    auto inert = [&](SemanticIndex operand) {
        if (constexpr_member_read(operand))
            return true;
        while (node(operand).kind == SemanticNode::Kind::Conversion)
            operand =
                node(operand).as<SemanticNode::Kind::Conversion>().operand();
        const SemanticNode &o = node(operand);
        if (o.kind == SemanticNode::Kind::Constant)
            return true;
        if (o.kind != SemanticNode::Kind::Entity)
            return false;
        const Entity &x = a.entity_table[o.entity_a()];
        return x.kind == Entity::Kind::Enumerator ||
               (x.usable == Constness::Constant &&
                !x.type.cv().has(cv_volatile));
    };
    auto compared = n.as<SemanticNode::Kind::Binary>();
    return (constexpr_member_read(compared.left()) ||
            constexpr_member_read(compared.right())) &&
           inert(compared.left()) && inert(compared.right()) &&
           r.unit.integer_value(index, &folded);
}

bool Emitter::complex(QualifiedType t) const
{
    const Type &k = record(t);
    if (k.kind != Type::Kind::Complex || t.cv().has(cv_volatile))
        return false;
    Scalar part = Scalar::I64;
    /* (a long double part is a wide object of its own, in memory) */
    if (wide(k.operand) && !is_int128(wide_kind(k.operand)))
        return true;
    return scalar_of(k.operand, part) &&
           (part == Scalar::F32 || part == Scalar::F64);
}

bool Emitter::atomic_of(QualifiedType t, Scalar &s) const
{
    const Type &k = record(t);
    return k.kind == Type::Kind::Atomic && scalar_of(k.operand, s);
}

/* [impl.clang] AAPCS64's va_list, a 32-byte structure (x86-64's is an array
   of one __va_list_tag; Apple's is a pointer, a scalar: scalar_of) */
bool Emitter::va_list_record(QualifiedType t) const
{
    const Type &k = record(t);
    return r.target == vir::Target::A64Linux &&
           k.kind == Type::Kind::Fundamental &&
           k.fundamental == FundamentalType::BuiltinVaList;
}

bool Emitter::wide(QualifiedType t) const
{
    Passing unused;
    return wide_passing(t, false, unused);
}

Wide Emitter::wide_kind(QualifiedType t) const
{
    const Type &k = record(t);
    if (k.kind != Type::Kind::Fundamental || t.cv().has(cv_volatile))
        return Wide::None;
    /* Windows x64 has the 128-bit integers (by the address of a copy); its
       long double is a double and no other wide float is built */
    if (r.windows) {
        if (k.fundamental == FundamentalType::Int128)
            return Wide::Signed128;
        if (k.fundamental == FundamentalType::UnsignedInt128)
            return Wide::Unsigned128;
        /* (a half in a floating register, as SysV's) */
        if (k.fundamental == FundamentalType::Float16)
            return Wide::Half;
        if (k.fundamental == FundamentalType::Bfloat16)
            return Wide::Bfloat;
        return Wide::None;
    }
    bool x64 = r.target == vir::Target::X8664linux;
    bool linux_target = x64 || r.target == vir::Target::A64Linux;
    if (!linux_target && r.target != vir::Target::A64Darwin)
        return Wide::None;
    switch (k.fundamental) {
    case FundamentalType::Int128:
        return Wide::Signed128;
    case FundamentalType::UnsignedInt128:
        return Wide::Unsigned128;
    case FundamentalType::Float128:
        if (linux_target)
            return Wide::Quad;
        return Wide::None;
    case FundamentalType::LongDouble:
        /* (Apple's is double's format: a scalar, scalar_of) */
        if (!linux_target || a.size_of_type(t) != 16)
            return Wide::None;
        if (x64)
            return Wide::X87;
        return Wide::Quad;
    case FundamentalType::Float16:
    case FundamentalType::Bfloat16:
        if (k.fundamental == FundamentalType::Float16)
            return Wide::Half;
        return Wide::Bfloat;
    default:
        return Wide::None;
    }
}

bool Emitter::wide_passing(QualifiedType t, bool result, Passing &out) const
{
    Wide w = wide_kind(t);
    if (w == Wide::None)
        return false;
    out = passing_of(w, r.target == vir::Target::X8664linux, result);
    out.scalar = (w == Wide::Half || w == Wide::Bfloat) &&
                 r.target == vir::Target::A64Darwin;
    return true;
}

vir::Type Emitter::whole_vector(uint64_t bytes) const
{
    /* (without SSE2 there is no vector register to use) */
    if (r.target != vir::Target::X8664linux || !r.integer_vector_bytes ||
        bytes > r.vector_bytes)
        return vir::Type::Void;
    if (bytes == 16)
        return vir::Type::I64x2;
    if (bytes == 32)
        return vir::Type::I64x4;
    if (bytes == 64)
        return vir::Type::I64x8;
    return vir::Type::Void;
}

/* ... and with the integer instructions of its width: AVX2's, AVX-512BW's */
vir::Type Emitter::integer_vector(uint64_t bytes) const
{
    if (bytes > r.integer_vector_bytes)
        return vir::Type::Void;
    return whole_vector(bytes);
}

/* an object of type t copied: a vector's bytes as one value */
void Emitter::copy_object(const Address &to, const Address &from,
                          QualifiedType t)
{
    if (vector(t) && to.align >= 8 && from.align >= 8) {
        vir::Type whole = whole_vector(a.size_of_type(t));
        if (whole != vir::Type::Void) {
            b->store_vector(to.at, b->load_vector(from.at, whole, from.align),
                            to.align);
            return;
        }
    }
    b->copy(to.at, to.align, from.at, from.align, copy_size(t));
}

bool Emitter::vector(QualifiedType t) const
{
    const Type &k = record(t);
    if (!is_vector_kind(k.kind) || t.cv().has(cv_volatile))
        return false;
    /* (a boolean vector is packed bits) */
    Scalar element = Scalar::I64;
    return scalar_of(k.operand, element) && element != Scalar::Bool;
}

bool Emitter::scalar_of(QualifiedType t, Scalar &s) const
{
    const Type &k = record(t);
    if (k.kind == Type::Kind::Pointer || k.kind == Type::Kind::BlockPointer) {
        s = Scalar::Ptr;
        return true;
    }
    /* [abi:data-member-pointers] the member's offset, -1 null */
    if (data_member_pointer(t)) {
        /* (Microsoft's, of a class without virtual bases, is a four-byte
           offset; one with is more words: not built) */
        s = Scalar::I64;
        if (r.windows) {
            s = Scalar::I32;
            return a.size_of_type(t) == 4;
        }
        return true;
    }
    FundamentalType f = k.fundamental;
    if (k.kind == Type::Kind::Enumeration) {
        Optional<sema::Enum> e = a.as_enumeration(t);
        if (!e)
            return false;
        f = e->underlying();
    } else if (k.kind != Type::Kind::Fundamental)
        return false;
    switch (f) {
    case FundamentalType::Bool:
        s = Scalar::Bool;
        return true;
    case FundamentalType::StdNullptrT:
        /* [basic.fundamental]/14: its value is the null pointer's */
        s = Scalar::Ptr;
        return true;
    case FundamentalType::Float:
        s = Scalar::F32;
        return true;
    case FundamentalType::Double:
        s = Scalar::F64;
        return true;
    case FundamentalType::LongDouble:
        s = Scalar::F64;
        return r.target == vir::Target::A64Darwin || r.windows;
    case FundamentalType::BuiltinVaList:
        s = Scalar::Ptr;
        return r.target == vir::Target::A64Darwin;
    case FundamentalType::Char:
    case FundamentalType::SignedChar:
    case FundamentalType::UnsignedChar:
    case FundamentalType::Char8T:
    case FundamentalType::Char16T:
    case FundamentalType::Char32T:
    case FundamentalType::WcharT:
    case FundamentalType::ShortInt:
    case FundamentalType::UnsignedShortInt:
    case FundamentalType::Int:
    case FundamentalType::UnsignedInt:
    case FundamentalType::LongInt:
    case FundamentalType::UnsignedLongInt:
    case FundamentalType::LongLongInt:
    case FundamentalType::UnsignedLongLongInt:
        break;
    default:
        return false;
    }
    unsigned width = fundamental_type_width(r.behavior, f);
    bool is_signed = fundamental_type_is_signed(r.behavior, f);
    static constexpr std::array<std::array<Scalar, 2>, 4> by_width = {{
        {Scalar::U8, Scalar::I8},
        {Scalar::U16, Scalar::I16},
        {Scalar::U32, Scalar::I32},
        {Scalar::U64, Scalar::I64},
    }};
    size_t row = 0;
    switch (width) {
    case 8:
        row = 0;
        break;
    case 16:
        row = 1;
        break;
    case 32:
        row = 2;
        break;
    case 64:
        row = 3;
        break;
    default:
        return false;
    }
    s = by_width[row][is_signed];
    return true;
}

bool Emitter::referee_of(QualifiedType t, QualifiedType &to) const
{
    const Type &k = record(t);
    if (k.kind != Type::Kind::LvalueReference &&
        k.kind != Type::Kind::RvalueReference)
        return false;
    to = k.operand;
    return true;
}

bool Emitter::piece_of(QualifiedType t, Scalar &s) const
{
    QualifiedType to;
    if (referee_of(t, to)) {
        s = Scalar::Ptr;
        return true;
    }
    return scalar_of(t, s);
}

uint32_t Emitter::align_of(QualifiedType t) const
{
    uint64_t align = a.alignment_of_type(t);
    if (!align)
        return 1;
    return static_cast<uint32_t>(align);
}

bool Emitter::fields_of(QualifiedType t, uint64_t base,
                        OwnedArray<Field> &out) const
{
    Scalar s = Scalar::I64;
    if (piece_of(t, s)) {
        out.append({.offset = base, .scalar = s});
        return true;
    }
    const Type &k = record(t);
    Wide w = wide_kind(t);
    if (is_int128(w)) {
        out.append({.offset = base, .scalar = Scalar::I64});
        out.append({.offset = base + 8, .scalar = Scalar::I64});
        return true;
    }
    /* SysV: a half is SSE class, but INTEGER if another member shares its
       eightbyte (a union with its bits) */
    if ((w == Wide::Half || w == Wide::Bfloat) &&
        r.target == vir::Target::X8664linux) {
        out.append({.offset = base, .scalar = Scalar::U16, .half = true});
        return true;
    }
    /* SysV 3.2.3: the X87 class: an argument in memory */
    if (w == Wide::X87 && r.target == vir::Target::X8664linux) {
        out.append({.offset = base, .scalar = Scalar::I64, .x87 = true});
        return true;
    }
    /* a quad is a vector register's, like a 16-byte vector but another
       base type of a homogeneous aggregate: marked F64 (argument_of) */
    if (w == Wide::Quad) {
        out.append({.offset = base, .scalar = Scalar::F64, .vector = 16});
        return true;
    }
    if (vector(t)) {
        /* (SysV's one-lane 8-byte vectors and wider ones: not yet) */
        uint64_t size = a.size_of_type(t);
        bool wide_vector = r.target == vir::Target::X8664linux &&
                           (size == 32 || size == 64) && base == 0 &&
                           align_of(t) == size;
        if (size != 16 && !wide_vector &&
            (size != 8 || a.size_of_type(k.operand) == 8))
            return false;
        out.append({.offset = base,
                    .scalar = Scalar::I64,
                    .vector = static_cast<uint8_t>(size)});
        return true;
    }
    if (k.kind == Type::Kind::Array) {
        uint64_t element = a.size_of_type(k.operand);
        uint64_t size = a.size_of_type(t);
        if (!element)
            return false;
        for (uint64_t at = 0; at < size; at += element)
            if (!fields_of(k.operand, base + at, out))
                return false;
        return true;
    }
    if (k.kind == Type::Kind::Atomic)
        return fields_of(k.operand, base, out);
    /* ([abi:calls] as a structure of its two parts) */
    if (complex(t))
        return fields_of(k.operand, base, out) &&
               fields_of(k.operand, base + a.size_of_type(k.operand), out);
    /* [abi:member-function-pointers] struct { fnptr_t ptr; ptrdiff_t adj; } */
    if (member_function_pointer(t)) {
        out.append({.offset = base, .scalar = Scalar::Ptr});
        out.append({.offset = base + 8, .scalar = Scalar::I64});
        return true;
    }
    if (k.kind != Type::Kind::ClassType)
        return false;
    const Entity &c = a.entity_table[k.entity];
    if (c.details().virtual_base_count)
        return false;
    uint64_t before = out.size(), unnamed = 0;
    for (sema::Base bi : a.bases_of(c)) {
        const Entity &base_class = a.entity_table[bi];
        if (base_class.virtual_base ||
            !fields_of(base_class.type, base + base_class.details().offset,
                       out))
            return false;
    }
    for (sema::Field m : a.members_of(c)) {
        const Entity &member = a.entity_table[m];
        /* (the bases' subobjects are members too: walked above) */
        if (member.base_subobject)
            continue;
        if (member.bit_field) {
            /* an integer in every byte it occupies.  An unnamed one is
               padding to SysV, but keeps AAPCS64's aggregate from being
               homogeneous ([impl.clang]) */
            uint64_t width = member.details().bit_width;
            if (!width || (!member.name && r.target == vir::Target::X8664linux))
                continue;
            uint64_t first = member.details().bit_offset;
            for (uint64_t at = first / 8; at <= (first + width - 1) / 8; at++) {
                out.append({.offset = base + at, .scalar = Scalar::U8});
                if (!member.name)
                    unnamed++;
            }
            continue;
        }
        if (!fields_of(member.type, base + member.details().offset, out))
            return false;
    }
    /* (a class of unnamed bit-fields alone is empty to clang: not yet) */
    return !unnamed || out.size() - before > unnamed;
}

/* the type of the one member that is all of a class (of classes so, one
   inside another), else t */
QualifiedType Emitter::sole_member(QualifiedType t) const
{
    const Type &k = record(t);
    if (k.kind != Type::Kind::ClassType)
        return t;
    const Entity &c = a.entity_table[k.entity];
    if (c.details().virtual_base_count || !a.bases_of(c).empty())
        return t;
    QualifiedType only = t;
    uint32_t members = 0;
    for (sema::Field m : a.members_of(c)) {
        const Entity &member = a.entity_table[m];
        if (member.bit_field)
            return t;
        only = member.type;
        members++;
    }
    if (members != 1 || a.size_of_type(only) != a.size_of_type(t) ||
        align_of(only) != align_of(t))
        return t;
    return sole_member(only);
}

bool Emitter::argument_of(QualifiedType t, bool result, Argument &out) const
{
    out = {};
    out.type = t;
    if (piece_of(t, out.scalar))
        return true;
    const Type &k = record(t);
    if (!in_memory(t))
        return false;
    out.aggregate = true;
    uint64_t size = a.size_of_type(t);
    uint32_t align = align_of(t);
    /* (a signature group holds the size in 28 bits and the alignment's
       log2 in 4, SPEC-vir.md 9) */
    /* (SysV: an argument in memory, at the most alignment a group says, as
       the C lowering's) */
    if (r.target == vir::Target::X8664linux && !result && align == 65536 &&
        size < uint64_t{1} << 28 && k.kind == Type::Kind::ClassType &&
        a.passes_in_registers(a.class_of(k.entity))) {
        out.passing = {
            .kind = Passing::Kind::Memory, .size = size, .align = 32768};
        return true;
    }
    if (size >= uint64_t{1} << 28 || align > 32768) {
        /* AAPCS64 B.4: by the address of a copy, which a signature's group
           cannot say for such an alignment */
        if (result || r.target == vir::Target::X8664linux ||
            k.kind != Type::Kind::ClassType || size <= 64 || align > 65536)
            return false;
        out.indirect = true;
        out.scalar = Scalar::Ptr;
        return true;
    }
    if (k.kind == Type::Kind::ClassType &&
        !a.passes_in_registers(a.class_of(k.entity))) {
        /* [abi:calls]: a class non-trivial for the purposes of calls is
           passed by the address of a temporary, returned through it */
        out.indirect = true;
        out.scalar = Scalar::Ptr;
        out.passing = {
            .kind = Passing::Kind::Result, .size = size, .align = align};
        return true;
    }
    if (r.windows) {
        /* [abi:calls] Windows x64: a class of 1, 2, 4 or 8 bytes in one
           integer register, any other by the address of a copy (a result
           through a pointer in rcx); vectors, wide scalars and the like
           are not built yet */
        /* (a vector argument of 16 bytes or more is by the address of a
           copy as any other; one returned is in xmm0, a wider one through
           a pointer) */
        /* (a half itself is in a floating register; a class of one is the
           small class's integer) */
        if (wide(t) &&
            (wide_kind(t) == Wide::Half || wide_kind(t) == Wide::Bfloat))
            return wide_passing(t, result, out.passing);
        /* (by its bytes alone, so lanes without a scalar form, __bf16's,
           pass the same) */
        bool plain_vector =
            is_vector_kind(k.kind) && !bool_vector(t) && size >= 16;
        if ((plain_vector || (wide(t) && is_int128(wide_kind(t)))) && result &&
            size == 16) {
            /* (clang's: a 16-byte vector or __int128 result is in xmm0) */
            out.passing = {.kind = Passing::Kind::Registers,
                           .pieces = 1,
                           .classes = {vir::VirClassV128},
                           .size = 16,
                           .align = align};
            return true;
        }
        bool small = size == 1 || size == 2 || size == 4 || size == 8;
        /* (a vector of 8 bytes or less is one integer register, as clang's
           Windows x64: the bits of a small aggregate) */
        /* (of integer lanes: floating lanes are passed in a vector register
           there, which this lowering does not give a small vector) */
        Scalar lane = Scalar::I64;
        bool small_vector = is_vector_kind(k.kind) && !plain_vector && small &&
                            !bool_vector(t) && scalar_of(k.operand, lane) &&
                            !::codegen::gen::scalar_is_float(lane);
        if ((wide(t) && !is_int128(wide_kind(t))) ||
            (is_vector_kind(k.kind) && !plain_vector && !small_vector) ||
            va_list_record(t) || bool_vector(t))
            return false;
        /* (a _Complex float is eight bytes, one integer register, as the C
           lowering passes it; a _Complex double is sixteen: memory) */
        bool complex_float = k.kind == Type::Kind::Complex && size == 8;
        /* (a member function pointer, a class to the convention) */
        bool class_like = k.kind == Type::Kind::ClassType ||
                          k.kind == Type::Kind::PointerToMember;
        if ((small && class_like) || small_vector || complex_float) {
            out.passing = {.kind = Passing::Kind::Registers,
                           .pieces = 1,
                           .classes = {vir::VirClassInt},
                           .size = size,
                           .align = align};
            return true;
        }
        Passing::Kind kind = Passing::Kind::Memory;
        if (result)
            kind = Passing::Kind::Result;
        out.passing = {.kind = kind, .size = size, .align = align};
        return true;
    }
    if (va_list_record(t)) {
        out.passing.kind = Passing::Kind::Memory;
        if (result)
            out.passing.kind = Passing::Kind::Result;
        out.passing.size = size;
        out.passing.align = align;
        return true;
    }
    /* (x86-64 passes up to 64 packed bits as it does 8 bytes) */
    if (bool_vector(t))
        return r.target == vir::Target::X8664linux && size <= 8 &&
               vector_passing(t, result, out.passing);
    if (lone_half(t)) {
        out.passing =
            passing_of(Wide::Half, r.target == vir::Target::X8664linux, result);
        return true;
    }
    if (is_vector_kind(k.kind))
        return vector_passing(t, result, out.passing);
    if (wide(t))
        return wide_passing(t, result, out.passing);
    /* a class of one __int128 or quad word alone travels as it does */
    if (QualifiedType only = sole_member(t); only != t && wide(only))
        return wide_passing(only, result, out.passing);
    if (size > 64) {
        /* larger than any register aggregate (AAPCS64's homogeneous
           aggregate of four quad words, SysV's two eightbytes): in memory,
           without listing a large layout's fields */
        Passing::Kind kind = Passing::Kind::Memory;
        if (result)
            kind = Passing::Kind::Result;
        out.passing = {.kind = kind, .size = size, .align = align};
        return true;
    }
    /* SysV 3.2.3: a _Complex long double is the COMPLEX_X87 class, returned
       in st(0) and st(1) (each a v128 piece of VIR's, vir::GROUP_X87) */
    if (result && r.target == vir::Target::X8664linux && complex(t) &&
        wide_kind(k.operand) == Wide::X87) {
        out.passing = {.kind = Passing::Kind::Registers,
                       .pieces = 2,
                       .classes = {vir::VirClassV128, vir::VirClassV128},
                       .offsets = {0, 16},
                       .size = 32,
                       .align = 16,
                       .x87 = true};
        return true;
    }
    OwnedArray<Field> fields;
    if (!fields_of(t, 0, fields))
        return false;
    for (const Field &x : fields)
        if (x.x87) {
            /* (a class of the long double alone is a result in st(0): not
               built) */
            if (result && size <= 16)
                return false;
            Passing::Kind where = Passing::Kind::Memory;
            if (result)
                where = Passing::Kind::Result;
            out.passing = {.kind = where, .size = size, .align = align};
            return true;
        }
    /* (quads and 16-byte vectors together: not homogeneous, not built) */
    bool quads = false, vectors = false;
    for (const Field &x : fields)
        if (x.vector == 16 && x.scalar == Scalar::F64)
            quads = true;
        else if (x.vector == 16)
            vectors = true;
    if (quads && vectors)
        return false;
    std::sort(
        fields.data(), fields.data() + fields.size(),
        [](const Field &x, const Field &y) { return x.offset < y.offset; });
    /* (the registers' alignment on arm64 is the members', not the class's) */
    if (r.target != vir::Target::X8664linux && align == 16 && size <= 16 &&
        !needs_even_pair(t))
        align = 8;
    return ::codegen::gen::classify(r.target, fields.data(), fields.size(),
                                    size, align, result, out.passing,
                                    r.vector_bytes);
}

/* AAPCS64 C.3-C.4 and B.4, SysV 3.2.3, as the C lowering's
   virbuild_classify: 16 bytes in one vector register, 8 in a
   floating-point one, a larger one on arm64 by reference */
bool Emitter::vector_passing(QualifiedType t, bool result, Passing &out) const
{
    bool a64 =
        r.target == vir::Target::A64Linux || r.target == vir::Target::A64Darwin;
    if (!a64 && r.target != vir::Target::X8664linux)
        return false;
    uint64_t size = a.size_of_type(t);
    out = {};
    out.size = size;
    out.align = align_of(t);
    uint64_t element = a.size_of_type(record(t).operand);
    if (!a64) {
        /* clang's classes: up to 4 bytes INTEGER, 8 bytes SSE (a
           <1 x double> argument in memory); past the widest register, an
           argument in memory and a result in up to four of them */
        if (size <= 4) {
            out.kind = Passing::Kind::Registers;
            out.pieces = 1;
            out.classes[0] = vir::VirClassInt;
            return true;
        }
        Scalar s = Scalar::I64;
        bool one_double = size == 8 && element == 8 &&
                          scalar_of(record(t).operand, s) &&
                          ::codegen::gen::scalar_is_float(s);
        if (one_double && !result) {
            out.kind = Passing::Kind::Memory;
            return true;
        }
        if (size > 16) {
            /* (a vector of __int128: not yet) */
            if (element > 8 || out.align > 256 || !std::has_single_bit(size))
                return false;
            /* one AVX or AVX-512 register holds it */
            uint8_t whole = vir::VirClassV256;
            if (size == 64)
                whole = vir::VirClassV512;
            if (size <= r.vector_bytes) {
                out.kind = Passing::Kind::Registers;
                out.pieces = 1;
                out.classes[0] = whole;
                return true;
            }
            out.kind = Passing::Kind::Memory;
            if (!result)
                return true;
            if (size > uint64_t{4} * r.vector_bytes) {
                out.kind = Passing::Kind::Result;
                return true;
            }
            out.kind = Passing::Kind::Registers;
            out.pieces = static_cast<uint8_t>(size / r.vector_bytes);
            uint8_t each = vir::VirClassV128;
            if (r.vector_bytes == 32)
                each = vir::VirClassV256;
            else if (r.vector_bytes == 64)
                each = vir::VirClassV512;
            for (uint32_t i = 0; i < out.pieces; i++) {
                out.classes[i] = each;
                out.offsets[i] = static_cast<uint8_t>(i * r.vector_bytes);
            }
            return true;
        }
    }
    if (size == 16 || size == 8) {
        out.kind = Passing::Kind::Registers;
        out.pieces = 1;
        out.classes[0] = vir::VirClassF64;
        if (size == 16)
            out.classes[0] = vir::VirClassV128;
        return true;
    }
    if (!a64 || size <= 16 || out.align > 16)
        return false;
    out.kind = Passing::Kind::Memory;
    if (result)
        out.kind = Passing::Kind::Result;
    return true;
}

/* the vector an operand holds, in a temporary of 16-byte alignment */
bool Emitter::vector_operand(SemanticIndex index, Address &x)
{
    const SemanticNode &n = node(index);
    x = temporary_object(n.type);
    return initialize(x, n.type, index);
}

/* [ext:gnu_vector_size] x = left op right, lane by lane, where VIR has the
   lanes' operation (SPEC-vir.md 7.5.2) */
bool Emitter::vector_binary(const Address &x, QualifiedType t,
                            PreprocessingOpOrPunc op, SemanticIndex left,
                            SemanticIndex right)
{
    if (op == PreprocessingOpOrPunc::Spaceship)
        return refuse("a three-way comparison");
    if (!vector(t))
        return refuse("an operator on this vector");
    Address first, second;
    QualifiedType first_type, second_type;
    if (!vector_side(left, node(right).type, first, first_type) ||
        !vector_side(right, node(left).type, second, second_type))
        return false;
    return vector_apply(x, t, op, first, first_type, second, second_type);
}

/* an operand of a vector operator as a vector object: a scalar one, which
   analysis leaves a scalar (and rejects where it would be truncated),
   converted to the other operand's element type, in every lane */
bool Emitter::vector_side(SemanticIndex index, QualifiedType other, Address &x,
                          QualifiedType &type)
{
    type = node(index).type;
    if (vector(type))
        return vector_operand(index, x);
    Scalar element = Scalar::I64, scalar = Scalar::I64;
    if (!vector(other) || !scalar_of(record(other).operand, element) ||
        !scalar_of(type, scalar) || scalar == Scalar::Ptr)
        return refuse("an operator on this vector");
    Value v = value(index);
    if (!v)
        return false;
    v = b->convert(v, scalar, element);
    type = other;
    x = temporary_object(other);
    uint64_t step = ::codegen::gen::scalar_size(element);
    for (uint64_t i = 0; i < record(other).bound; i++)
        b->store({.address = b->offset(x.at, static_cast<int64_t>(i * step)),
                  .scalar = element,
                  .align = align_at(x.align, i * step)},
                 v);
    return true;
}

/* the x86 instruction of a vector operator on lanes of element, else "" */
static const char *lane_mnemonic(PreprocessingOpOrPunc op, Scalar element)
{
    uint32_t lane = ::codegen::gen::scalar_size(element);
    uint32_t width = 0;
    if (lane == 2)
        width = 1;
    else if (lane == 4)
        width = 2;
    else if (lane == 8)
        width = 3;
    static constexpr std::array<const char *, 4> adds = {"paddb", "paddw",
                                                         "paddd", "paddq"};
    static constexpr std::array<const char *, 4> subs = {"psubb", "psubw",
                                                         "psubd", "psubq"};
    if (::codegen::gen::scalar_is_float(element))
        return "";
    switch (op) {
    case PreprocessingOpOrPunc::Plus:
        return adds[width];
    case PreprocessingOpOrPunc::Minus:
        return subs[width];
    case PreprocessingOpOrPunc::Star:
        if (lane == 2)
            return "pmullw";
        if (lane == 4)
            return "pmulld";
        return "";
    case PreprocessingOpOrPunc::Ampersand:
        return "pand";
    case PreprocessingOpOrPunc::Bar:
        return "por";
    case PreprocessingOpOrPunc::Caret:
        return "pxor";
    default:
        return "";
    }
}

/* ==, > and < of integer lanes of up to 4 bytes: pcmpeq and pcmpgt (the
   order is the signed one), the mask as wide as the lanes */
bool Emitter::vector_compare(const Address &x, vir::Type type,
                             PreprocessingOpOrPunc op, const Address &first,
                             QualifiedType first_type, const Address &second,
                             Scalar mask)
{
    Scalar s = Scalar::I64;
    if (!scalar_of(record(first_type).operand, s) ||
        ::codegen::gen::scalar_is_float(s) ||
        ::codegen::gen::scalar_size(s) != ::codegen::gen::scalar_size(mask) ||
        ::codegen::gen::scalar_size(s) > 4)
        return false;
    size_t lane = ::codegen::gen::scalar_size(s) / 2;
    static constexpr std::array<const char *, 3> equal = {"pcmpeqb", "pcmpeqw",
                                                          "pcmpeqd"};
    static constexpr std::array<const char *, 3> greater = {
        "pcmpgtb", "pcmpgtw", "pcmpgtd"};
    const char *mnemonic = "";
    bool swapped = false;
    if (op == PreprocessingOpOrPunc::EqualEqual) {
        mnemonic = equal[lane];
    } else if (::codegen::gen::scalar_is_signed(s) &&
               (op == PreprocessingOpOrPunc::Greater ||
                op == PreprocessingOpOrPunc::Less)) {
        mnemonic = greater[lane];
        swapped = op == PreprocessingOpOrPunc::Less;
    }
    uint32_t code = 0;
    if (!*mnemonic || !::codegen::x64_operator_named(mnemonic, -1, &code))
        return false;
    if (swapped)
        vector_operator(x, type, code, second, first);
    else
        vector_operator(x, type, code, first, second);
    return true;
}

/* x = first op second, the operands vector objects: one instruction where
   VIR has the lanes' operation (SPEC-vir.md 7.5.2), else lane by lane */
bool Emitter::vector_apply(const Address &x, QualifiedType t,
                           PreprocessingOpOrPunc op, const Address &first,
                           QualifiedType first_type, const Address &second,
                           QualifiedType second_type)
{
    Scalar element = Scalar::I64;
    if (!vector(t) || !vector(first_type) || !vector(second_type) ||
        !scalar_of(record(t).operand, element))
        return refuse("an operator on this vector");
    Scalar of_first = Scalar::I64;
    vir::Type wide = integer_vector(a.size_of_type(t));
    if (wide != vir::Type::Void && x.align >= 8 &&
        a.size_of_type(first_type) == a.size_of_type(t) &&
        vector_compare(x, wide, op, first, first_type, second, element))
        return true;
    if (wide != vir::Type::Void && x.align >= 8 &&
        a.size_of_type(first_type) == a.size_of_type(t)) {
        const char *mnemonic = lane_mnemonic(op, element);
        uint32_t code = 0;
        if (*mnemonic &&
            (a.size_of_type(t) != 16 || vir::type_size(wide) != 16 ||
             (::codegen::gen::scalar_size(element) == 1 &&
              (op == PreprocessingOpOrPunc::Plus ||
               op == PreprocessingOpOrPunc::Minus))) &&
            ::codegen::x64_operator_named(mnemonic, -1, &code)) {
            vector_operator(x, wide, code, first, second);
            return true;
        }
    }
    if (a.size_of_type(t) != 16 || a.size_of_type(first_type) != 16 ||
        !scalar_of(record(first_type).operand, of_first) ||
        ::codegen::gen::scalar_size(of_first) !=
            ::codegen::gen::scalar_size(element))
        return vector_lanes(x, t, op, first, first_type, second, second_type);
    uint32_t lane = ::codegen::gen::scalar_size(element);
    bool floating = ::codegen::gen::scalar_is_float(element);
    ::codegen::gen::Binary o = ::codegen::gen::Binary::Add;
    bool bitwise = false, built = false;
    switch (op) {
    case PreprocessingOpOrPunc::Plus:
        built = floating || lane >= 2;
        break;
    case PreprocessingOpOrPunc::Minus:
        o = ::codegen::gen::Binary::Sub;
        built = floating || lane >= 2;
        break;
    case PreprocessingOpOrPunc::Star:
        o = ::codegen::gen::Binary::Mul;
        built = floating || lane == 4;
        break;
    case PreprocessingOpOrPunc::Slash:
        o = ::codegen::gen::Binary::Div;
        built = floating;
        break;
    case PreprocessingOpOrPunc::Ampersand:
        o = ::codegen::gen::Binary::And;
        bitwise = true;
        built = !floating;
        break;
    case PreprocessingOpOrPunc::Bar:
        o = ::codegen::gen::Binary::Or;
        bitwise = true;
        built = !floating;
        break;
    case PreprocessingOpOrPunc::Caret:
        o = ::codegen::gen::Binary::Xor;
        bitwise = true;
        built = !floating;
        break;
    default:
        break;
    }
    if (!built)
        return vector_lanes(x, t, op, first, first_type, second, second_type);
    vir::Type type = vir::Type::I64x2;
    if (floating && lane == 4)
        type = vir::Type::F32x4;
    else if (floating)
        type = vir::Type::F64x2;
    else if (!bitwise && lane == 4)
        type = vir::Type::I32x4;
    else if (!bitwise && lane == 2)
        type = vir::Type::I16x8;
    Value l = b->load_vector(first.at, type, first.align);
    Value m = b->load_vector(second.at, type, second.align);
    Value made = b->binary(o, l, m, false, false);
    if (x.align >= 8) {
        b->store_vector(x.at, made, x.align);
        return true;
    }
    Address held = temporary_object(t);
    b->store_vector(held.at, made, held.align);
    copy_object(x, held, t);
    return true;
}

/* [ext:gnu_vector_size] one lane at a time: comparisons give -1 or 0,
   integer arithmetic wraps */
bool Emitter::vector_lanes(const Address &x, QualifiedType t,
                           PreprocessingOpOrPunc op, const Address &first,
                           QualifiedType first_type, const Address &second,
                           QualifiedType second_type)
{
    Scalar to = Scalar::I64, left = Scalar::I64, right = Scalar::I64;
    if (!scalar_of(record(t).operand, to) ||
        !scalar_of(record(first_type).operand, left) ||
        !scalar_of(record(second_type).operand, right) ||
        ::codegen::gen::scalar_size(left) !=
            ::codegen::gen::scalar_size(right) ||
        ::codegen::gen::scalar_is_float(left) !=
            ::codegen::gen::scalar_is_float(right) ||
        record(first_type).bound != record(t).bound ||
        record(second_type).bound != record(t).bound)
        return refuse("an operator on this vector");
    bool is_signed = ::codegen::gen::scalar_is_signed(left);
    bool comparison = false, logical = false, by_sign = false;
    Compare c = Compare::Eq;
    ::codegen::gen::Binary o = ::codegen::gen::Binary::Add;
    switch (op) {
    case PreprocessingOpOrPunc::EqualEqual:
        comparison = true;
        break;
    case PreprocessingOpOrPunc::ExclamationEqual:
        comparison = true;
        c = Compare::Ne;
        break;
    case PreprocessingOpOrPunc::Less:
        comparison = by_sign = true;
        c = Compare::Lt;
        break;
    case PreprocessingOpOrPunc::LessEqual:
        comparison = by_sign = true;
        c = Compare::Le;
        break;
    case PreprocessingOpOrPunc::Greater:
        comparison = by_sign = true;
        c = Compare::Gt;
        break;
    case PreprocessingOpOrPunc::GreaterEqual:
        comparison = by_sign = true;
        c = Compare::Ge;
        break;
    case PreprocessingOpOrPunc::AmpersandAmpersand:
        logical = true;
        o = ::codegen::gen::Binary::And;
        break;
    case PreprocessingOpOrPunc::BarBar:
        logical = true;
        o = ::codegen::gen::Binary::Or;
        break;
    case PreprocessingOpOrPunc::Plus:
        break;
    case PreprocessingOpOrPunc::Minus:
        o = ::codegen::gen::Binary::Sub;
        break;
    case PreprocessingOpOrPunc::Star:
        o = ::codegen::gen::Binary::Mul;
        break;
    case PreprocessingOpOrPunc::Slash:
        o = ::codegen::gen::Binary::Div;
        by_sign = true;
        break;
    case PreprocessingOpOrPunc::Percent:
        o = ::codegen::gen::Binary::Rem;
        by_sign = true;
        break;
    case PreprocessingOpOrPunc::Ampersand:
        o = ::codegen::gen::Binary::And;
        break;
    case PreprocessingOpOrPunc::Bar:
        o = ::codegen::gen::Binary::Or;
        break;
    case PreprocessingOpOrPunc::Caret:
        o = ::codegen::gen::Binary::Xor;
        break;
    case PreprocessingOpOrPunc::LessLess:
        o = ::codegen::gen::Binary::Shl;
        break;
    case PreprocessingOpOrPunc::GreaterGreater:
        o = ::codegen::gen::Binary::Shr;
        break;
    default:
        return refuse("an operator on this vector");
    }
    if (by_sign && is_signed != ::codegen::gen::scalar_is_signed(right))
        return refuse("an operator on vectors of mixed signedness");
    uint64_t step = ::codegen::gen::scalar_size(to);
    for (uint64_t i = 0; i < record(t).bound; i++) {
        Value l = load_lane(first, left, i);
        Value m = load_lane(second, right, i);
        Value made;
        if (comparison) {
            made = lane_mask(b->compare(c, l, m, is_signed), to);
        } else if (logical) {
            Value p = b->compare(Compare::Ne, l, constant(left, 0), false);
            Value q = b->compare(Compare::Ne, m, constant(right, 0), false);
            made = lane_mask(b->binary(o, p, q, false, false), to);
        } else {
            made = b->binary(o, l, m, is_signed, false);
        }
        b->store({.address = b->offset(x.at, static_cast<int64_t>(i * step)),
                  .scalar = to,
                  .align = align_at(x.align, i * step)},
                 made);
    }
    return true;
}

/* __builtin_reduce_and, _or and _xor of packed bits (their op 12 to 14) */
Value Emitter::bool_reduction(const SemanticNode &n, Scalar s)
{
    auto vector_node = n.as<SemanticNode::Kind::VectorShuffle>();
    const uint8_t builtin = vector_node.builtin();
    if (builtin < 12 || builtin > 14)
        return refused("a reduction of this vector");
    Address held;
    if (!materialize(vector_node.left(), held))
        return {};
    uint64_t lanes = record(node(vector_node.left()).type).bound;
    Value bits = b->integer(vir::Type::I64, 0);
    for (uint64_t i = 0; i * 8 < lanes; i++) {
        Value byte =
            b->convert(load_lane(held, Scalar::U8, i), Scalar::U8, Scalar::U64);
        bits = b->binary(
            Binary::Or, bits,
            b->binary(Binary::Shl, byte,
                      b->integer(vir::Type::I64, static_cast<int64_t>(i * 8)),
                      false, false),
            false, false);
    }
    uint64_t mask = UINT64_MAX;
    if (lanes < 64)
        mask = (uint64_t{1} << lanes) - 1;
    Value all = b->integer(vir::Type::I64, static_cast<int64_t>(mask));
    bits = b->binary(Binary::And, bits, all, false, false);
    Value made;
    if (builtin == 12)
        made = b->compare(Compare::Eq, bits, all, false);
    else if (builtin == 13)
        made =
            b->compare(Compare::Ne, bits, b->integer(vir::Type::I64, 0), false);
    else {
        for (int shift = 32; shift; shift /= 2)
            bits = b->binary(Binary::Xor, bits,
                             b->binary(Binary::Shr, bits,
                                       b->integer(vir::Type::I64, shift), false,
                                       false),
                             false, false);
        made =
            b->convert(b->binary(Binary::And, bits,
                                 b->integer(vir::Type::I64, 1), false, false),
                       Scalar::U64, Scalar::I32);
    }
    return b->convert(made, Scalar::I32, s);
}

/* a lane of packed bits, read */
Value Emitter::bool_lane(const SemanticNode &n, Scalar s)
{
    auto subscript = n.as<SemanticNode::Kind::Subscript>();
    Address x;
    if (!address_of(subscript.base(), x))
        return {};
    Value index = value(subscript.index());
    Scalar from = Scalar::I64;
    if (!index || !scalar_of(node(subscript.index()).type, from))
        return {};
    Value i = b->convert(index, from, Scalar::U64);
    Value byte_at =
        b->binary(Binary::Shr, i, b->integer(vir::Type::I64, 3), false, false);
    Value byte = b->load({.address = b->offset(x.at, byte_at),
                          .scalar = Scalar::U8,
                          .align = 1});
    Value bit =
        b->binary(Binary::And, i, b->integer(vir::Type::I64, 7), false, false);
    Value shifted =
        b->binary(Binary::Shr, b->convert(byte, Scalar::U8, Scalar::U64), bit,
                  false, false);
    Value low = b->binary(Binary::And, shifted, b->integer(vir::Type::I64, 1),
                          false, false);
    return b->convert(low, Scalar::U64, s);
}

Value Emitter::load_lane(const Address &x, Scalar s, uint64_t i)
{
    uint64_t at = i * ::codegen::gen::scalar_size(s);
    return b->load({.address = b->offset(x.at, static_cast<int64_t>(at)),
                    .scalar = s,
                    .align = align_at(x.align, at)});
}

/* an i32 0 or 1 as a lane of all zeros or all ones */
Value Emitter::lane_mask(Value truth_value, Scalar to)
{
    return b->negate(b->convert(truth_value, Scalar::I32, to));
}

/* [expr.unary.op] lane by lane */
bool Emitter::vector_unary(const Address &x, QualifiedType t,
                           PreprocessingOpOrPunc op, SemanticIndex operand)
{
    Scalar to = Scalar::I64, from = Scalar::I64;
    QualifiedType source = node(operand).type;
    if (!vector(t) || !vector(source) || !scalar_of(record(t).operand, to) ||
        !scalar_of(record(source).operand, from) ||
        record(source).bound != record(t).bound ||
        (op != PreprocessingOpOrPunc::Plus &&
         op != PreprocessingOpOrPunc::Minus &&
         op != PreprocessingOpOrPunc::Tilde &&
         op != PreprocessingOpOrPunc::Exclamation))
        return refuse("an operator on this vector");
    Address held;
    if (!vector_operand(operand, held))
        return false;
    uint64_t step = ::codegen::gen::scalar_size(to);
    for (uint64_t i = 0; i < record(t).bound; i++) {
        Value v = load_lane(held, from, i);
        if (op == PreprocessingOpOrPunc::Minus)
            v = b->negate(v);
        else if (op == PreprocessingOpOrPunc::Tilde)
            v = b->binary(::codegen::gen::Binary::Xor, v,
                          b->integer(v.type, -1), false, false);
        else if (op == PreprocessingOpOrPunc::Exclamation)
            v = lane_mask(b->compare(Compare::Eq, v, constant(from, 0), false),
                          to);
        b->store({.address = b->offset(x.at, static_cast<int64_t>(i * step)),
                  .scalar = to,
                  .align = align_at(x.align, i * step)},
                 v);
    }
    return true;
}

/* x where the i32 first_wins (0 or 1) is 1, else y */
Value Emitter::choose(Value first_wins, Value x, Value y)
{
    Value mask = first_wins;
    if (x.type == vir::Type::I64)
        mask = b->convert(mask, Scalar::U32, Scalar::I64);
    mask = b->negate(mask);
    Value differ = b->binary(::codegen::gen::Binary::Xor, x, y, false, false);
    Value kept =
        b->binary(::codegen::gen::Binary::And, differ, mask, false, false);
    return b->binary(::codegen::gen::Binary::Xor, y, kept, false, false);
}

/* [ext:clang_builtin_functions] one lane (or scalar) of
   __builtin_elementwise_min (kind 2), _max (3), _add_sat (4), _sub_sat (5)
   or _abs (8), and of the reductions (9 add, 10 max, 11 min, 12 and,
   13 or, 14 xor) */
Value Emitter::elementwise(uint8_t kind, Value x, Value y, Scalar s)
{
    using Op = ::codegen::gen::Binary;
    if (::codegen::gen::scalar_is_float(s)) {
        if (kind != 8)
            return refused("a floating-point elementwise builtin");
        /* the sign bit cleared */
        vir::Type bits = vir::Type::I64;
        int64_t magnitude = INT64_MAX;
        if (s == Scalar::F32) {
            bits = vir::Type::I32;
            magnitude = INT32_MAX;
        }
        Value v = b->binary(Op::And, b->bitcast(x, bits),
                            b->integer(bits, magnitude), false, false);
        return b->bitcast(v, ::codegen::gen::scalar_type(s));
    }
    if (s == Scalar::Ptr || s == Scalar::Bool)
        return refused("an elementwise builtin of this type");
    bool is_signed = ::codegen::gen::scalar_is_signed(s);
    uint32_t width = 8 * ::codegen::gen::scalar_size(s);
    /* the register's sign bit (a narrow lane is sign-extended) */
    int64_t sign_bit = 31;
    if (width == 64)
        sign_bit = 63;
    switch (kind) {
    case 2:
    case 11:
        return choose(b->compare(Compare::Lt, x, y, is_signed), x, y);
    case 3:
    case 10:
        return choose(b->compare(Compare::Gt, x, y, is_signed), x, y);
    case 8: {
        Value sign =
            b->binary(Op::Shr, x, b->integer(x.type, sign_bit), true, false);
        return b->binary(Op::Sub, b->binary(Op::Xor, x, sign, false, false),
                         sign, true, false);
    }
    case 19: {
        /* __builtin_elementwise_popcount: the lane's own bits */
        if (width < 32)
            x = b->binary(Op::And, x,
                          b->integer(x.type, (int64_t{1} << width) - 1), false,
                          false);
        return population(x);
    }
    case 9:
        return b->binary(Op::Add, x, y, false, false);
    case 23:
        /* __builtin_reduce_mul's product, wrapping in the lane's type */
        return b->binary(Op::Mul, x, y, false, false);
    case 12:
        return b->binary(Op::And, x, y, false, false);
    case 13:
        return b->binary(Op::Or, x, y, false, false);
    case 14:
        return b->binary(Op::Xor, x, y, false, false);
    case 4:
    case 5:
        break;
    default:
        return refused("an elementwise builtin");
    }
    Op o = Op::Add;
    if (kind == 5)
        o = Op::Sub;
    if (width < 64) {
        /* exact in 64 bits, then clamped to the type's range */
        Value widened_x = b->convert(x, s, Scalar::I64);
        Value widened_y = b->convert(y, s, Scalar::I64);
        Value wide = b->binary(o, widened_x, widened_y, true, false);
        int64_t high = (int64_t{1} << width) - 1, low = 0;
        if (is_signed) {
            high = (int64_t{1} << (width - 1)) - 1;
            low = -high - 1;
        }
        Value top = b->integer(vir::Type::I64, high);
        Value bottom = b->integer(vir::Type::I64, low);
        wide = choose(b->compare(Compare::Gt, wide, top, true), top, wide);
        wide =
            choose(b->compare(Compare::Lt, wide, bottom, true), bottom, wide);
        return b->convert(wide, Scalar::I64, s);
    }
    Value made = b->binary(o, x, y, false, false);
    if (!is_signed) {
        if (kind == 4)
            return choose(b->compare(Compare::Lt, made, x, false),
                          b->integer(made.type, -1), made);
        return choose(b->compare(Compare::Lt, x, y, false),
                      b->integer(made.type, 0), made);
    }
    /* overflow: the operands' signs agree (add) or differ (subtract) and
       the result's is not the first's */
    Value other = b->binary(Op::Xor, y, made, false, false);
    if (kind == 5)
        other = b->binary(Op::Xor, x, y, false, false);
    Value overflowed =
        b->binary(Op::And, b->binary(Op::Xor, x, made, false, false), other,
                  false, false);
    Value bound = b->binary(
        Op::Xor,
        b->binary(Op::Shr, x, b->integer(x.type, sign_bit), true, false),
        b->integer(x.type, INT64_MAX), false, false);
    return choose(b->compare(Compare::Lt, overflowed,
                             b->integer(overflowed.type, 0), true),
                  bound, made);
}

/* the builtins of a VectorShuffle node with a scalar result: the
   reductions and the elementwise ones of scalars */
Value Emitter::scalar_builtin(const SemanticNode &n, Scalar s)
{
    auto vector_node = n.as<SemanticNode::Kind::VectorShuffle>();
    const uint8_t builtin = vector_node.builtin();
    if ((builtin >= 9 && builtin <= 14) || builtin == 23) {
        QualifiedType source = node(vector_node.left()).type;
        if (bool_vector(source))
            return bool_reduction(n, s);
        if (!vector(source))
            return refused("a reduction of this vector");
        Address held;
        if (!vector_operand(vector_node.left(), held))
            return {};
        Value made = load_lane(held, s, 0);
        for (uint64_t i = 1; made && i < record(source).bound; i++)
            made = elementwise(builtin, made, load_lane(held, s, i), s);
        if (made && builtin == 23)
            made = b->convert(b->convert(made, s, Scalar::I64), Scalar::I64, s);
        return made;
    }
    if (builtin >= 17 && builtin <= 22 && builtin != 19 &&
        vector_node.lanes_count() <= 3) {
        /* the lane builtins of scalars */
        NodeList items = a.semantics.nodes(vector_node.lanes_first());
        std::array<Value, 3> v;
        for (uint32_t k = 0; k < vector_node.lanes_count(); k++) {
            v[k] = value(items[k]);
            if (!v[k])
                return {};
        }
        return elementwise_bits(builtin, s, v[0], v[1], v[2],
                                vector_node.lanes_count());
    }
    if (builtin == 16 && (s == Scalar::F32 || s == Scalar::F64)) {
        /* __builtin_elementwise_sqrt of a scalar */
        Value operand = value(vector_node.left());
        if (!operand)
            return {};
        return b->square_root(operand);
    }
    Stencil stencil;
    if (builtin >= 15 && r.unit.generic_stencil(n, &stencil))
        return stencil_call(n, stencil, none_value);
    if (builtin != 2 && builtin != 3 && builtin != 4 && builtin != 5 &&
        builtin != 8 && builtin != 19)
        return refused("a type-generic vector builtin");
    Value x = value(vector_node.left());
    if (!x)
        return {};
    Value y = x;
    if (builtin != 8 && builtin != 19)
        y = value(vector_node.right());
    if (!y)
        return {};
    return elementwise(builtin, x, y, s);
}

/* the lane builtins x86-64's code generator has no instruction for
   (__builtin_elementwise_fshl, fshr, bitreverse, clzg, ctzg): a scalar
   operation per lane, as LLVM expands them.  count operands: x, y, z */
Value Emitter::elementwise_bits(uint8_t kind, Scalar s, Value x, Value y,
                                Value z, uint32_t count)
{
    if (::codegen::gen::scalar_is_float(s) || s == Scalar::Ptr ||
        s == Scalar::Bool)
        return refused("an elementwise builtin of this type");
    if (kind == 20) {
        Name named = {.text = "bitreverse", .length = 10};
        return bit_operation(named, named, x, y, 1, s, s);
    }
    if (kind == 21) {
        Name named = {.text = "clzg", .length = 4};
        return bit_operation(named, named, x, y, count, s, s);
    }
    if (kind == 22) {
        Name named = {.text = "ctzg", .length = 4};
        return bit_operation(named, named, x, y, count, s, s);
    }
    /* fshl and fshr: the lane's bits, the shift taken modulo the width */
    uint32_t width = 8 * ::codegen::gen::scalar_size(s);
    uint64_t mask = ~uint64_t{0} >> (64 - width);
    auto wide = [&](Value v) {
        return op(Binary::And, b->convert(v, s, Scalar::I64), word(mask));
    };
    Value high = wide(x), low = wide(y);
    Value by = op(Binary::And, wide(z), word(width - 1));
    Value inverse = op(Binary::Sub, word(width - 1), by);
    Value joined;
    if (kind == 17) {
        Value upper = op(Binary::Shl, high, by);
        Value halved = op(Binary::Shr, low, word(1));
        Value lower = op(Binary::Shr, halved, inverse);
        joined = op(Binary::Or, upper, lower);
    } else {
        Value lower = op(Binary::Shr, low, by);
        Value doubled = op(Binary::Shl, high, word(1));
        Value upper = op(Binary::Shl, doubled, inverse);
        joined = op(Binary::Or, lower, upper);
    }
    joined = op(Binary::And, joined, word(mask));
    Value kept = high;
    if (kind == 18)
        kept = low;
    Value moved = b->convert(b->compare(Compare::Ne, by, word(0), false),
                             Scalar::U32, Scalar::I64);
    Value m = op(Binary::Sub, word(0), moved);
    Value first_operand_2746 = op(Binary::And, joined, m);
    Value second_operand_2746 =
        op(Binary::And, kept, op(Binary::Xor, m, word(~uint64_t{0})));
    Value result = op(Binary::Or, first_operand_2746, second_operand_2746);
    return b->convert(result, Scalar::I64, s);
}

bool Emitter::elementwise_operator(uint8_t kind, Scalar s, uint64_t bytes,
                                   uint32_t &code) const
{
    uint32_t lane = ::codegen::gen::scalar_size(s);
    if (integer_vector(bytes) == vir::Type::Void ||
        ::codegen::gen::scalar_is_float(s) || lane > 2)
        return false;
    bool is_signed = ::codegen::gen::scalar_is_signed(s);
    const char *mnemonic = "";
    /* (min and max: signed words and unsigned bytes alone have an
       operator) */
    bool baseline = (lane == 2) == is_signed;
    if (kind == 2 && baseline) {
        if (lane == 2)
            mnemonic = "pminsw";
        else if (!is_signed)
            mnemonic = "pminub";
    } else if (kind == 3 && baseline) {
        if (lane == 2)
            mnemonic = "pmaxsw";
        else if (!is_signed)
            mnemonic = "pmaxub";
    } else if (kind == 4) {
        static constexpr std::array<std::array<const char *, 2>, 2> sums = {
            {{"paddusb", "paddsb"}, {"paddusw", "paddsw"}}};
        mnemonic = sums[lane - 1][static_cast<size_t>(is_signed)];
    } else if (kind == 5) {
        static constexpr std::array<std::array<const char *, 2>, 2>
            differences = {{{"psubusb", "psubsb"}, {"psubusw", "psubsw"}}};
        mnemonic = differences[lane - 1][static_cast<size_t>(is_signed)];
    }
    return *mnemonic && ::codegen::x64_operator_named(mnemonic, -1, &code);
}

/* ... and with a vector result: __builtin_shufflevector (kind 0) and the
   elementwise ones */
bool Emitter::vector_builtin(const Address &x, QualifiedType t,
                             const SemanticNode &n)
{
    auto vector_node = n.as<SemanticNode::Kind::VectorShuffle>();
    const uint8_t builtin = vector_node.builtin();
    Scalar s = Scalar::I64;
    Stencil stencil;
    if (builtin >= 15 && r.unit.generic_stencil(n, &stencil)) {
        stencil_call(n, stencil, x);
        return !*why;
    }
    if (builtin == 15 && vector_node.lanes_count() == 3 &&
        r.target != vir::Target::X8664linux && vector(t) &&
        scalar_of(record(t).operand, s) &&
        (s == Scalar::F32 || s == Scalar::F64)) {
        /* __builtin_elementwise_fma: a fused multiply-add per lane */
        NodeList items = a.semantics.nodes(vector_node.lanes_first());
        std::array<Address, 3> from;
        for (uint32_t k = 0; k < 3; k++)
            if (!vector_operand(items[k], from[k]))
                return false;
        Address made = temporary_object(t);
        uint64_t size = ::codegen::gen::scalar_size(s);
        for (uint32_t i = 0; i < record(t).bound; i++)
            b->store(
                {.address = b->offset(made.at, static_cast<int64_t>(i * size)),
                 .scalar = s,
                 .align = align_at(made.align, i * size)},
                b->fused_multiply_add(load_lane(from[0], s, i),
                                      load_lane(from[1], s, i),
                                      load_lane(from[2], s, i)));
        copy_object(x, made, t);
        return true;
    }
    if (builtin == 16 && vector(t) && scalar_of(record(t).operand, s) &&
        (s == Scalar::F32 || s == Scalar::F64)) {
        /* __builtin_elementwise_sqrt: a square root per lane */
        Address from;
        if (!vector_operand(vector_node.left(), from))
            return false;
        Address made = temporary_object(t);
        uint64_t size = ::codegen::gen::scalar_size(s);
        for (uint32_t i = 0; i < record(t).bound; i++)
            b->store(
                {.address = b->offset(made.at, static_cast<int64_t>(i * size)),
                 .scalar = s,
                 .align = align_at(made.align, i * size)},
                b->square_root(load_lane(from, s, i)));
        copy_object(x, made, t);
        return true;
    }
    if (builtin >= 17 && builtin <= 22 && builtin != 19 && vector(t) &&
        scalar_of(record(t).operand, s)) {
        /* a scalar operation per lane */
        NodeList items = a.semantics.nodes(vector_node.lanes_first());
        std::array<Address, 3> lanes_of;
        if (vector_node.lanes_count() > 3)
            return refuse("a type-generic vector builtin");
        for (uint32_t k = 0; k < vector_node.lanes_count(); k++)
            if (!vector_operand(items[k], lanes_of[k]))
                return false;
        Address made = temporary_object(t);
        uint64_t size = ::codegen::gen::scalar_size(s);
        for (uint32_t i = 0; i < record(t).bound; i++) {
            std::array<Value, 3> v;
            for (uint32_t k = 0; k < vector_node.lanes_count(); k++)
                v[k] = load_lane(lanes_of[k], s, i);
            Value lane = elementwise_bits(builtin, s, v[0], v[1], v[2],
                                          vector_node.lanes_count());
            if (!lane)
                return false;
            b->store(
                {.address = b->offset(made.at, static_cast<int64_t>(i * size)),
                 .scalar = s,
                 .align = align_at(made.align, i * size)},
                lane);
        }
        copy_object(x, made, t);
        return true;
    }
    if (!vector(t) || !vector(node(vector_node.left()).type) ||
        !scalar_of(record(t).operand, s) ||
        (builtin != 0 && builtin != 2 && builtin != 3 && builtin != 4 &&
         builtin != 5 && builtin != 8 && builtin != 19))
        return refuse("a type-generic vector builtin");
    Address first, second;
    if (!vector_operand(vector_node.left(), first))
        return false;
    second = first;
    if (builtin != 8 && builtin != 19 &&
        !vector_operand(vector_node.right(), second))
        return false;
    uint64_t step = ::codegen::gen::scalar_size(s);
    NodeList indices;
    uint64_t lanes = record(t).bound,
             of_first = record(node(vector_node.left()).type).bound;
    if (!builtin) {
        indices = a.semantics.nodes(vector_node.lanes_first());
        lanes = vector_node.lanes_count();
    }
    /* the first operand's first lanes in order: its bytes */
    if (!builtin && lanes <= of_first) {
        uint64_t k = 0;
        while (k < lanes && node(indices[static_cast<uint32_t>(k)]).value == k)
            k++;
        if (k == lanes) {
            b->copy(x.at, x.align, first.at, first.align, lanes * step);
            return true;
        }
    }
    uint32_t code = 0;
    if (elementwise_operator(builtin, s, a.size_of_type(t), code) &&
        x.align >= 8) {
        vector_operator(x, integer_vector(a.size_of_type(t)), code, first,
                        second);
        return true;
    }
    /* (x may be an operand's object: built apart) */
    Address made = temporary_object(t);
    if (!builtin && r.target == vir::Target::X8664linux &&
        a.size_of_type(t) == 16 &&
        a.size_of_type(node(vector_node.left()).type) == 16 &&
        of_first == lanes) {
        std::array<int, 16> bytes;
        int size = static_cast<int>(step);
        for (int i = 0; i < 16; i++) {
            auto index = static_cast<int64_t>(
                node(indices[static_cast<uint32_t>(i / size)]).value);
            bytes[static_cast<size_t>(i)] = -1;
            if (index >= 0)
                bytes[static_cast<size_t>(i)] =
                    static_cast<int>(index) * size + i % size;
        }
        ::codegen::X86Shuffle shuffle;
        if (r.integer_vector_bytes &&
            ::codegen::x64_shuffle_of(bytes.data(), &shuffle)) {
            shuffled(x, shuffle, first, second);
            return true;
        }
    }
    for (uint32_t i = 0; i < lanes; i++) {
        Value v;
        if (builtin) {
            Value first_operand_2891 = load_lane(first, s, i);
            Value second_operand_2891 = load_lane(second, s, i);
            v = elementwise(builtin, first_operand_2891, second_operand_2891,
                            s);
        } else {
            auto index = static_cast<int64_t>(node(indices[i]).value);
            /* (-1: any value) */
            if (index < 0)
                v = constant(s, 0);
            else if (static_cast<uint64_t>(index) < of_first)
                v = load_lane(first, s, static_cast<uint64_t>(index));
            else
                v = load_lane(second, s,
                              static_cast<uint64_t>(index) - of_first);
        }
        if (!v)
            return false;
        b->store({.address = b->offset(made.at, static_cast<int64_t>(i * step)),
                  .scalar = s,
                  .align = align_at(made.align, i * step)},
                 v);
    }
    copy_object(x, made, t);
    return true;
}

bool Emitter::signature_of(QualifiedType function_type, bool with_this,
                           Signature &signature, Argument &result,
                           bool &returns, OwnedArray<Argument> &parameters,
                           bool with_vtt) const
{
    const Type &f = record(function_type);
    signature_reason = "not a function type";
    if (f.kind != Type::Kind::Function)
        return false;
    if (f.variadic)
        signature.variadic();
    if (r.windows)
        signature.microsoft();
    returns = true;
    const Type &rt = record(f.operand);
    if (rt.kind == Type::Kind::Fundamental &&
        rt.fundamental == FundamentalType::Void)
        returns = false;
    else if (!argument_of(f.operand, true, result)) {
        signature_reason = passing_reason(f.operand);
        return false;
    } else if (result.aggregate)
        signature.result(result.passing);
    else
        signature.result(result.scalar);
    if (with_this)
        signature.parameter(Scalar::Ptr);
    if (with_vtt)
        signature.parameter(Scalar::Ptr);
    for (QualifiedType p :
         a.type_table.parameters(function_type.unqualified())) {
        Argument x;
        if (!argument_of(p, false, x)) {
            signature_reason = passing_reason(p);
            return false;
        }
        if (x.aggregate && !x.indirect)
            signature.parameter(x.passing);
        else
            signature.parameter(x.scalar);
        parameters.append(x);
    }
    return true;
}

void Emitter::collect_cases(SemanticIndex statement)
{
    if (!statement)
        return;
    const SemanticNode &n = node(statement);
    if (n.kind < SemanticNode::Kind::Block ||
        n.kind > SemanticNode::Kind::NullStatement ||
        n.kind == SemanticNode::Kind::SwitchStatement ||
        n.kind == SemanticNode::Kind::DeclarationStatement ||
        n.kind == SemanticNode::Kind::ExpressionStatement ||
        n.kind == SemanticNode::Kind::ReturnStatement)
        return;
    if (n.kind == SemanticNode::Kind::CaseLabel ||
        n.kind == SemanticNode::Kind::DefaultLabel)
        case_targets.append({.node = statement, .label = b->label()});
    if (n.kind == SemanticNode::Kind::Block ||
        n.kind == SemanticNode::Kind::Declarations) {
        uint32_t first = 0, count = 0;
        if (n.kind == SemanticNode::Kind::Block) {
            auto held = n.as<SemanticNode::Kind::Block>();
            first = held.statements_first();
            count = held.statements_count();
        } else {
            auto list = n.as<SemanticNode::Kind::Declarations>();
            first = list.declarations_first();
            count = list.declarations_count();
        }
        NodeList items = a.semantics.nodes(first);
        for (uint32_t i = 0; i < count; i++)
            collect_cases(items[i]);
        return;
    }
    if (n.kind == SemanticNode::Kind::TryStatement)
        return;
    for (SemanticIndex child : n.children())
        collect_cases(child);
}

/* whether control can enter the statement other than at its start */
bool Emitter::has_label(SemanticIndex statement) const
{
    if (!statement)
        return false;
    /* only a statement's substatements: the other fields are not all
       nodes */
    const SemanticNode &n = node(statement);
    switch (n.kind) {
    case SemanticNode::Kind::CaseLabel:
    case SemanticNode::Kind::DefaultLabel:
    case SemanticNode::Kind::IdentifierLabel:
        return true;
    case SemanticNode::Kind::Block:
    case SemanticNode::Kind::Declarations: {
        uint32_t first = 0, count = 0;
        if (n.kind == SemanticNode::Kind::Block) {
            auto held = n.as<SemanticNode::Kind::Block>();
            first = held.statements_first();
            count = held.statements_count();
        } else {
            auto list = n.as<SemanticNode::Kind::Declarations>();
            first = list.declarations_first();
            count = list.declarations_count();
        }
        NodeList items = a.semantics.nodes(first);
        for (uint32_t i = 0; i < count; i++)
            if (has_label(items[i]))
                return true;
        return false;
    }
    case SemanticNode::Kind::IfStatement: {
        auto chosen = n.as<SemanticNode::Kind::IfStatement>();
        return has_label(chosen.substatement()) ||
               has_label(chosen.otherwise());
    }
    case SemanticNode::Kind::WhileStatement:
        return has_label(
            n.as<SemanticNode::Kind::WhileStatement>().substatement());
    case SemanticNode::Kind::SwitchStatement:
        return has_label(
            n.as<SemanticNode::Kind::SwitchStatement>().substatement());
    case SemanticNode::Kind::DoStatement:
        return has_label(
            n.as<SemanticNode::Kind::DoStatement>().substatement());
    case SemanticNode::Kind::ForStatement:
        return has_label(
            n.as<SemanticNode::Kind::ForStatement>().substatement());
    default:
        return false;
    }
}

/* [stmt.switch]/5: control goes to the case label whose constant equals
   the condition's value, else to the default label, else past the
   statement */
bool Emitter::selection(const SemanticNode &n)
{
    if (n.kind == SemanticNode::Kind::SwitchStatement)
        return switch_statement(n);
    auto chosen = n.as<SemanticNode::Kind::IfStatement>();
    /* if consteval: at run time only the other substatement */
    if (chosen.mode() == 2)
        return statement(chosen.otherwise());
    if (chosen.mode() == 1) {
        /* [stmt.if]/2: if constexpr, or [impl.clang] a constant
           condition: the substatement it selects */
        SemanticIndex selected = chosen.otherwise(),
                      other = chosen.substatement();
        if (chosen.selected()) {
            selected = chosen.substatement();
            other = chosen.otherwise();
        }
        if (!has_label(other))
            return statement(selected);
        /* a jump reaches into the other: built too, entered only so */
        Label done = b->label();
        if (!statement(selected))
            return false;
        if (!b->is_terminated())
            b->branch(done);
        b->place(b->label());
        if (!statement(other))
            return false;
        b->place(done);
        return true;
    }
    Label then = b->label(), otherwise = b->label(), done = b->label();
    auto declared = cleanups.size();
    if (!condition(chosen.condition(), then, otherwise))
        return false;
    b->place(then);
    if (!statement(chosen.substatement()))
        return false;
    if (!b->is_terminated())
        b->branch(done);
    b->place(otherwise);
    if (!statement(chosen.otherwise()))
        return false;
    b->place(done);
    return leave(declared, true);
}

/* a switch of this many labels is one VIR switch (jump table, bit set or
   search by the target's lowering); fewer stay a chain of compares */
constexpr uint32_t SWITCH_ARMS_MIN = 4;

/* the case labels first..last as one VIR switch on v (of scalar s), false
   when two of them overlap (the chain keeps their order) */
bool Emitter::switch_dispatch(Value v, Scalar s, Label fallback, uint32_t first,
                              uint32_t last)
{
    Scalar width = Scalar::I32;
    /* (an unsigned 64-bit selector too: its case values need the 64 bits) */
    if (::codegen::gen::scalar_size(s) == 8)
        width = Scalar::I64;
    uint64_t mask = 0xffffffffu;
    if (width == Scalar::I64)
        mask = ~uint64_t{0};
    OwnedArray<::codegen::gen::SwitchArm> arms;
    for (uint32_t i = first; i < last; i++) {
        const SemanticNode &c = node(case_targets[i].node);
        if (c.kind == SemanticNode::Kind::DefaultLabel)
            continue;
        auto label = c.as<SemanticNode::Kind::CaseLabel>();
        uint64_t lo = label.low() & mask, hi = lo;
        if (label.range_end()) {
            /* (a GNU range lo ... hi) */
            uint64_t top = node(label.range_end()).value;
            hi = top & mask;
            bool empty = hi < lo;
            if (::codegen::gen::scalar_is_signed(s))
                empty = static_cast<int64_t>(top) <
                        static_cast<int64_t>(label.low());
            if (empty)
                continue;
        }
        Label to = case_targets[i].label;
        if (lo > hi) {
            /* (a signed range across the sign: VIR's are unsigned) */
            arms.append({.lo = lo, .hi = mask, .target = to});
            lo = 0;
        }
        arms.append({.lo = lo, .hi = hi, .target = to});
    }
    std::sort(arms.begin(), arms.end(),
              [](const ::codegen::gen::SwitchArm &x,
                 const ::codegen::gen::SwitchArm &y) { return x.lo < y.lo; });
    for (uint32_t i = 1; i < arms.size(); i++)
        if (arms[i].lo <= arms[i - 1].hi)
            return false;
    Value selector = v;
    if (width != s)
        selector = b->convert(v, s, width);
    b->switch_on(selector, fallback, arms.data(), arms.size());
    return true;
}

bool Emitter::switch_statement(const SemanticNode &n)
{
    /* [stmt.pre]/5: a variable the condition declares lives to the end of
       the statement */
    auto declared = cleanups.size();
    auto chosen = n.as<SemanticNode::Kind::SwitchStatement>();
    SemanticIndex selector = chosen.condition();
    if (node(selector).kind == SemanticNode::Kind::ConditionDeclaration) {
        auto declares =
            node(selector).as<SemanticNode::Kind::ConditionDeclaration>();
        if (!declaration(node(declares.declaration())))
            return false;
        selector = declares.condition();
    }
    /* [impl.clang]: a constant condition (c) is the condition's value */
    if (chosen.constant_condition())
        selector = chosen.constant_condition();
    /* [ext:gnu_int128] an __int128 condition: its two words, each case compared
       with both (the case values are analysis's 64 bits, extended) */
    Wide w = wide_kind(node(selector).type);
    bool is_wide = is_int128(w);
    Scalar s = Scalar::I64;
    if (!is_wide && (!scalar_of(node(selector).type, s) ||
                     ::codegen::gen::scalar_is_float(s)))
        return refuse("a switch condition that is not an integer");
    Value v, high;
    {
        FullExpression whole(*this);
        if (is_wide) {
            Address x;
            if (!wide_operand(selector, x))
                return false;
            v = word_at(x, 0);
            high = word_at(x, 1);
        } else {
            v = value(selector);
        }
        if (!v || !whole.end())
            return false;
    }
    vir::Type t = ::codegen::gen::scalar_type(s);
    auto first = case_targets.size();
    collect_cases(chosen.substatement());
    auto last = case_targets.size();
    Label exit = b->label(), fallback = exit;
    for (uint32_t i = first; i < last; i++)
        if (node(case_targets[i].node).kind == SemanticNode::Kind::DefaultLabel)
            fallback = case_targets[i].label;
    bool dispatched = !is_wide && last - first >= SWITCH_ARMS_MIN &&
                      switch_dispatch(v, s, fallback, first, last);
    for (uint32_t i = first; i < last && !dispatched; i++) {
        const SemanticNode &c = node(case_targets[i].node);
        if (c.kind == SemanticNode::Kind::DefaultLabel)
            continue;
        auto label = c.as<SemanticNode::Kind::CaseLabel>();
        auto lo = static_cast<int64_t>(label.low());
        if (is_wide && label.range_end())
            return refuse("a GNU case range in a switch on a 128-bit integer");
        /* an empty GNU range lo ... hi matches nothing */
        if (label.range_end()) {
            auto top = node(label.range_end()).value;
            bool empty_range = top < label.low();
            if (::codegen::gen::scalar_is_signed(s))
                empty_range = static_cast<int64_t>(top) < lo;
            if (empty_range)
                continue;
        }
        Label next = b->label();
        Value hit;
        if (label.range_end()) {
            /* (a GNU case range lo ... hi: (v - lo) <= (hi - lo),
               unsigned) */
            /* (unsigned: the width may not fit the signed type) */
            auto width = static_cast<int64_t>(
                static_cast<uint64_t>(node(label.range_end()).value) -
                label.low());
            Value offset = b->binary(::codegen::gen::Binary::Sub, v,
                                     b->integer(t, lo), false, false);
            hit = b->compare(::codegen::gen::Compare::Le, offset,
                             b->integer(t, width), false);
        } else if (is_wide) {
            /* (64 bits cannot say whether an unsigned case above 2^63 had
               high bits set) */
            if (w == Wide::Unsigned128 && lo < 0)
                return refuse("a case above 2^63 in a switch on an unsigned "
                              "128-bit integer");
            uint64_t top = 0;
            if (lo < 0)
                top = ~uint64_t{0};
            Value low_differs =
                op(::codegen::gen::Binary::Xor, v, word(label.low()));
            Value high_differs =
                op(::codegen::gen::Binary::Xor, high, word(top));
            hit = b->compare(
                ::codegen::gen::Compare::Eq,
                op(::codegen::gen::Binary::Or, low_differs, high_differs),
                word(0), false);
        } else {
            hit = b->compare(::codegen::gen::Compare::Eq, v, b->integer(t, lo),
                             false);
        }
        b->branch_if(hit, case_targets[i].label, next);
        b->place(next);
    }
    if (!dispatched)
        b->branch(fallback);
    /* (statements before the first label are reached by no path) */
    Label unreachable = b->label();
    b->place(unreachable);
    Loop l;
    l.exit = exit;
    l.cleanups = cleanups.size();
    l.is_switch = true;
    loops.append(l);
    bool built = statement(chosen.substatement());
    loops.resize(loops.size() - 1);
    case_targets.resize(first);
    if (!built)
        return false;
    b->place(exit);
    return leave(declared, true);
}

bool Emitter::declares(SemanticIndex block, EntityIndex e) const
{
    const SemanticNode &n = node(block);
    if (n.kind == SemanticNode::Kind::DeclarationStatement)
        return n.entity_a() == e;
    if (n.kind != SemanticNode::Kind::Block &&
        n.kind != SemanticNode::Kind::Declarations)
        return false;
    uint32_t first = 0, count = 0;
    if (n.kind == SemanticNode::Kind::Block) {
        auto held = n.as<SemanticNode::Kind::Block>();
        first = held.statements_first();
        count = held.statements_count();
    } else {
        auto list = n.as<SemanticNode::Kind::Declarations>();
        first = list.declarations_first();
        count = list.declarations_count();
    }
    NodeList items = a.semantics.nodes(first);
    for (uint32_t i = 0; i < count; i++) {
        const SemanticNode &item = node(items[i]);
        if (item.kind != SemanticNode::Kind::Block && declares(items[i], e))
            return true;
    }
    return false;
}

const char *Emitter::passing_reason(QualifiedType t) const
{
    switch (record(t).kind) {
    case Type::Kind::Fundamental:
        return "a parameter or result of a fundamental type with no scalar "
               "form";
    case Type::Kind::ClassType:
        return "a parameter or result of a class the calling convention "
               "rules do not cover yet";
    case Type::Kind::PointerToMember:
        return "a parameter or result of a pointer to member";
    default:
        return "a parameter or result of a type of a kind with no passing rule";
    }
}

Address Emitter::temporary_object(QualifiedType t)
{
    /* (rounded up to whole words: an aggregate's pieces are stored whole) */
    uint64_t size = (a.size_of_type(t) + 7) & ~static_cast<uint64_t>(7);
    uint32_t align = align_of(t);
    align = std::max<uint32_t>(align, 8);
    return {.at = local_slot(size, align), .align = align};
}

bool Emitter::build(vir::Function *f)
{
    const Entity &x = a.entity_table[r.function];
    if (x.kind != Entity::Kind::Function || !x.definition)
        return refuse("not a function definition");
    const SemanticNode &body = node(x.definition);
    if (body.kind != SemanticNode::Kind::FunctionBody)
        return refuse("a definition whose body is not a function body");
    auto parts = body.as<SemanticNode::Kind::FunctionBody>();
    /* [class.this]/1: a non-static member function's `this` is the first
       parameter entity */
    uint32_t declared = record(x.type).parameter_count;
    bool with_this = parts.parameters_count() == declared + 1;
    if (!with_this && parts.parameters_count() != declared)
        return refuse("parameters that are not the function type's");
    Signature signature;
    OwnedArray<Argument> declared_arguments;
    bool with_vtt = r.variant == 2;
    if (!signature_of(x.type, with_this, signature, result_argument, has_result,
                      declared_arguments, with_vtt))
        return refuse(signature_reason);
    result_scalar = result_argument.scalar;
    bool returns_this = structors_return_this() &&
                        (x.special == Entity::SpecialMember::Constructor ||
                         x.special == Entity::SpecialMember::Destructor);
    if (returns_this)
        signature.result(Scalar::Ptr);
    FunctionBuilder builder(f, r.target, r.symbol, signature, r.windows);
    b = builder;
    /* -g: what runs before the first statement is the prologue's, at the
       function's own location, which the code generator puts for 0 */
    if (r.has_locations)
        b->location(0);
    if (record(a.entity_table[r.function].type).variadic)
        b->variadic();
    CheckedSpan<const uint32_t> items =
        a.semantics.items(parts.parameters_first());
    OwnedArray<Argument> arguments;
    for (uint32_t i = 0; i < parts.parameters_count(); i++) {
        if (with_this && i == 0) {
            Argument t;
            t.type = a.entity_table[entity_index_in(items[0])].type;
            t.scalar = Scalar::Ptr;
            arguments.append(t);
        } else {
            const Argument &p =
                declared_arguments[i - static_cast<uint32_t>(with_this)];
            arguments.append(p);
        }
    }
    /* each parameter's entity, 0 for the VTT's, which follows this */
    OwnedArray<uint32_t> entities;
    for (uint32_t i = 0; i < parts.parameters_count(); i++) {
        entities.append(items[i]);
        if (i == 0 && with_vtt)
            entities.append(0);
    }
    if (with_vtt) {
        OwnedArray<Argument> with;
        for (uint32_t i = 0; i < arguments.size(); i++) {
            with.append(arguments[i]);
            if (i == 0) {
                Argument v;
                v.scalar = Scalar::Ptr;
                with.append(v);
            }
        }
        arguments.clear();
        for (const Argument &p : with)
            arguments.append(p);
    }
    auto count = arguments.size();
    if (r.variant)
        structor_this = entity_index_in(items[0]);
    /* SPEC-vir.md 9.3: every param first */
    if (has_result && result_argument.aggregate &&
        result_argument.passing.kind == Passing::Kind::Result)
        result_object = b->result_pointer();
    if (has_result && result_argument.aggregate) {
        named_return = a.index_of(a.named_return_variable(parts.block()));
        /* (one in an inner block with a destructor is destroyed when its
           block is left without a return) */
        QualifiedType destructible;
        named_inner = named_return && !declares(parts.block(), named_return) &&
                      a.element_destructor(result_argument.type, destructible);
    }
    OwnedArray<Value> pieces;
    OwnedArray<uint32_t> first_piece;
    for (uint32_t i = 0; i < count; i++) {
        const Argument &p = arguments[i];
        first_piece.append(pieces.size());
        Value incoming;
        if (!p.aggregate || p.indirect) {
            pieces.append(b->parameter(i, p.scalar));
        } else if (p.passing.kind == Passing::Kind::Registers) {
            for (uint32_t k = 0; k < p.passing.pieces; k++)
                pieces.append(b->parameter_piece(i, k, p.passing.classes[k]));
        } else {
            /* (the bytes' address, SPEC-vir.md 9.3) */
            pieces.append(b->parameter(i, Scalar::Ptr));
            incoming = pieces.back();
        }
        memory_parameters.append(incoming);
    }
    if (with_vtt)
        vtt_parameter = pieces[first_piece[1]];
    if (returns_this)
        returned_this = pieces[first_piece[0]];
    for (uint32_t i = 0; i < count; i++) {
        const Argument &p = arguments[i];
        /* (an unnamed parameter the callee destroys is still destroyed) */
        bool unnamed_destroyed =
            !entities[i] && p.aggregate && a.destroyed_by_callee(p.type);
        if (!entities[i] && !unnamed_destroyed)
            continue;
        if (p.aggregate) {
            /* the parameter object: the incoming bytes or the caller's
               temporary, or a slot the pieces are stored to */
            Local l;
            stack_object = true;
            if (entities[i])
                l.entity = entity_index_in(entities[i]);
            l.object = true;
            l.reference = true;
            l.referee = p.type;
            Address at = {.align = align_of(p.type)};
            if (p.indirect || p.passing.kind != Passing::Kind::Registers)
                at.at = pieces[first_piece[i]];
            else {
                at = temporary_object(p.type);
                b->store_pieces(p.passing, at.at, at.align,
                                pieces.data() + first_piece[i]);
            }
            l.place = {
                .address = at.at, .scalar = Scalar::I8, .align = at.align};
            if (entities[i]) {
                locals.append(l);
                if (p.indirect || p.passing.kind != Passing::Kind::Registers)
                    describe_indirect(l.entity, at.at);
                else
                    describe(l);
            }
            /* [impl.clang] trivial_abi: a class with a destructor passed
               as C's struct is destroyed by the function called */
            Cleanup c;
            if (a.destroyed_by_callee(p.type) && cleanup_of(p.type, at.at, c))
                cleanups.append(c);
            continue;
        }
        Value v = b->from_piece(pieces[first_piece[i]], p.scalar);
        Local l;
        /* (the function type drops a parameter's top-level cv-qualifiers,
           [dcl.fct]/5; its entity keeps them) */
        EntityIndex e = entity_index_in(entities[i]);
        if (!add_local(e, a.entity_table[e].type, l))
            return false;
        b->store(l.place, v);
        if (with_this && i == 0)
            this_entity = e;
    }
    if (this_entity)
        for (const Local &l : locals)
            if (l.entity == this_entity && !l.reference)
                this_value = b->load(l.place);
    /* (always_inline too is left out, as by the C front end) */
    if (r.instruments && !x.gnu_flags.has(GnuFlag::NoInstrument) &&
        !x.gnu_flags.has(GnuFlag::AlwaysInline)) {
        uint32_t enter = 0, exit = 0;
        if (!r.unit.instrument_symbols(&enter, &exit))
            return refuse("the instrumentation hooks");
        instrumented = true;
        b->instrument(enter, exit, r.symbol);
    }
    Label entry, start;
    open_entry(entry, start);
    if (r.variant == 3) {
        if (!complete_destructor(body))
            return false;
        return finish_function(entry, start);
    }
    /* [class.base.init]/13: the members and bases, then the body; a
       destructor's ([class.dtor]/13): the body, then its members and
       bases */
    /* [except.pre]/1 a function-try-block: around the member
       initializations, the body and a destructor's destruction of the
       subobjects */
    if (parts.handlers())
        begin_try(node(parts.handlers()));
    if (parts.member_initializers()) {
        if (!member_initializations(parts.member_initializers()))
            return false;
    }
    if (parts.destructions()) {
        epilogue = b->label();
        has_epilogue = true;
        epilogue_cleaned = r.exceptions && !parts.handlers() &&
                           subobject_cleanups(parts.destructions());
    }
    debug_body = parts.block();
    if (!statement(parts.block()))
        return false;
    if (has_epilogue) {
        if (!b->is_terminated())
            b->branch(epilogue);
        b->place(epilogue);
        has_epilogue = false;
        if (epilogue_cleaned) {
            /* each subobject destroyed with the ones after it on the pad */
            while (!cleanups.empty()) {
                size_t top = cleanups.size() - 1;
                if (!exit_cleanup(top))
                    return false;
                cleanups.resize(top);
            }
            epilogue_cleaned = false;
        } else {
            destroying_subobjects = true;
            if (!statement(parts.destructions()))
                return false;
        }
    }
    if (parts.handlers() &&
        !end_try(node(parts.handlers()),
                 x.special == Entity::SpecialMember::Constructor ||
                     x.special == Entity::SpecialMember::Destructor))
        return false;
    if (!b->is_terminated() && !has_result && !leave(0, false))
        return false;
    if (!b->is_terminated()) {
        if (!has_result)
            leave_void();
        else if (r.is_main)
            b->return_value(b->to_piece(
                b->integer(::codegen::gen::scalar_type(result_scalar), 0),
                result_scalar));
        else
            /* [stmt.return]/2: flowing off the end of a value-returning
               function is undefined */
            b->trap();
    }
    return finish_function(entry, start);
}

void Emitter::open_entry(Label &entry, Label &start)
{
    if (!clears_flags)
        return;
    entry = b->label();
    start = b->label();
    b->branch(entry);
    b->place(start);
}

bool Emitter::finish_function(Label entry, Label start)
{
    if (tails != tail_wanted)
        return refuse("a musttail call of this form");
    if (!emit_pads())
        return false;
    if (clears_flags) {
        b->place(entry);
        for (Value flag : temporary_flags)
            b->store({.address = flag, .scalar = Scalar::U8, .align = 1},
                     b->integer(vir::Type::I32, 0));
        b->branch(start);
    }
    if (!b->finish())
        return refuse("a VIR limit");
    b->take_named_blocks(r.named_blocks);
    return true;
}

/* [impl.clang] the complete object destructor of a class with virtual
   bases: the base object one with the class's own VTT, then the virtual
   bases destroyed */
bool Emitter::complete_destructor(const SemanticNode &body)
{
    const Entity &x = a.entity_table[r.function];
    /* [class.dtor]/13: the virtual bases are destroyed though the base
       object destructor throws: each on the pad of the call, after the ones
       constructed after it */
    bool throwing = r.exceptions && !function_cannot_throw(x);
    bool cleaned =
        throwing &&
        subobject_cleanups(
            body.as<SemanticNode::Kind::FunctionBody>().destructions(), true);
    if (throwing && !cleaned)
        return refuse("a destructor that may throw");
    SymbolIndex base = r.unit.base_symbol_of(r.function);
    SymbolIndex table = r.unit.vtt_symbol_of(x.enclosing);
    if (!base || !table)
        return refuse("a destructor variant without a symbol");
    Local self;
    for (const Local &l : locals)
        if (l.entity == structor_this)
            self = l;
    pending_structor = true;
    Value first_operand_3624 = b->symbol_address(base.index);
    Value second_operand_3624 = b->load(self.place);
    Value third_operand_3624 = b->symbol_address(table.index);
    call_symbol(first_operand_3624, x.type, !throwing, second_operand_3624, {},
                none_value, third_operand_3624);
    if (*why)
        return false;
    if (cleaned) {
        while (!cleanups.empty()) {
            size_t top = cleanups.size() - 1;
            if (!exit_cleanup(top))
                return false;
            cleanups.resize(top);
        }
    } else if (!statement(body.as<SemanticNode::Kind::FunctionBody>()
                              .destructions())) {
        return false;
    }
    if (!b->is_terminated())
        leave_void();
    return true;
}

bool Emitter::at_this(SemanticIndex n) const
{
    for (;;) {
        const SemanticNode &x = node(n);
        if (x.kind == SemanticNode::Kind::Entity)
            return structor_this && x.entity_a() == structor_this;
        if (x.kind == SemanticNode::Kind::Address)
            n = x.as<SemanticNode::Kind::Address>().operand();
        else if (x.kind == SemanticNode::Kind::Indirection)
            n = x.as<SemanticNode::Kind::Indirection>().operand();
        else if (x.kind == SemanticNode::Kind::Conversion &&
                 x.conversion() == ConversionKind::LvalueToRvalue)
            n = x.as<SemanticNode::Kind::Conversion>().operand();
        else
            return false;
    }
}

Value Emitter::subobject_vtt(SemanticIndex index)
{
    if (!r.variant)
        return {};
    const SemanticNode &x = node(index);
    EntityIndex base;
    if (x.kind == SemanticNode::Kind::Member &&
        a.entity_table[x.entity_b()].base_subobject &&
        at_this(x.as<SemanticNode::Kind::Member>().object()))
        base = x.entity_b();
    else if (x.kind == SemanticNode::Kind::Indirection) {
        const SemanticNode &p =
            node(x.as<SemanticNode::Kind::Indirection>().operand());
        if (p.kind == SemanticNode::Kind::Conversion &&
            p.conversion() == ConversionKind::DerivedToBase &&
            at_this(p.as<SemanticNode::Kind::Conversion>().operand()))
            base = p.entity_b();
        else if (r.variant == 2 && at_this(index))
            /* [class.base.init]/6: a delegation */
            return vtt_parameter;
    }
    if (!base)
        return {};
    EntityIndex k = a.entity_table[r.function].enclosing;
    uint32_t at = UINT32_MAX;
    if (!r.unit.sub_vtt(k, base, &at))
        return refused("a base without a sub-VTT");
    if (at == UINT32_MAX)
        return {};
    Value table = vtt_parameter;
    if (r.variant != 2) {
        SymbolIndex symbol = r.unit.vtt_symbol_of(k);
        if (!symbol)
            return refused("a VTT not emitted");
        table = b->symbol_address(symbol.index);
    }
    return b->offset(table, int64_t{at} * 8);
}

bool Emitter::of_other_variant(const SemanticNode &n) const
{
    if (n.as<SemanticNode::Kind::ExpressionStatement>().variant() ==
        SemanticAnalysis::complete_object_only)
        return r.variant == 2;
    return r.variant == 3;
}

/* a return from a function without a result: the locals destroyed, then
   a destructor's members and bases */
bool Emitter::return_void()
{
    if (!leave(0, false))
        return false;
    if (has_epilogue)
        b->branch(epilogue);
    else
        leave_void();
    return true;
}

void Emitter::leave_void()
{
    if (returned_this.id)
        b->return_value(returned_this);
    else
        b->return_void();
}

/* [class.dtor]/13, [except.ctor]/3: a destructor body that throws
   destroys the members and bases: one pad cleanup for each Destroy of the
   epilogue block, the first to be destroyed run first.  False (nothing
   pushed) for any other form */
bool Emitter::subobject_cleanups(SemanticIndex block, bool complete)
{
    const SemanticNode &n = node(block);
    if (n.kind != SemanticNode::Kind::Block || !cleanups.empty())
        return false;
    auto list = n.as<SemanticNode::Kind::Block>();
    NodeList items = a.semantics.nodes(list.statements_first());
    OwnedArray<Cleanup> made;
    for (uint32_t i = 0; i < list.statements_count(); i++) {
        const SemanticNode &s = node(items[i]);
        SemanticIndex operand = {};
        bool whole = false;
        SemanticIndex evaluated = {};
        if (s.kind == SemanticNode::Kind::ExpressionStatement)
            evaluated =
                s.as<SemanticNode::Kind::ExpressionStatement>().expression();
        if (evaluated && node(evaluated).kind == SemanticNode::Kind::Destroy) {
            operand =
                node(evaluated).as<SemanticNode::Kind::Destroy>().object();
        } else if (s.kind == SemanticNode::Kind::ArrayLoop &&
                   s.as<SemanticNode::Kind::ArrayLoop>().backwards()) {
            /* a member array's elements, last first: element[i] is
               *(array + i) */
            auto loop = s.as<SemanticNode::Kind::ArrayLoop>();
            const SemanticNode &step = node(loop.substatement());
            SemanticIndex destroy = {};
            if (step.kind == SemanticNode::Kind::ExpressionStatement)
                destroy = step.as<SemanticNode::Kind::ExpressionStatement>()
                              .expression();
            if (!destroy || node(destroy).kind != SemanticNode::Kind::Destroy)
                return false;
            const SemanticNode &each =
                node(node(destroy).as<SemanticNode::Kind::Destroy>().object());
            if (each.kind != SemanticNode::Kind::Subscript)
                return false;
            const SemanticNode &decayed =
                node(each.as<SemanticNode::Kind::Subscript>().base());
            if (decayed.kind != SemanticNode::Kind::Conversion)
                return false;
            operand = decayed.as<SemanticNode::Kind::Conversion>().operand();
            whole = true;
            /* (the base object destructor the complete one calls destroys
               the members: only the virtual bases are the complete one's) */
            if (complete)
                continue;
        } else {
            return false;
        }
        /* (a virtual base's, in the complete object destructor alone) */
        if (!whole && of_other_variant(s))
            continue;
        Address x;
        if (!address_of(operand, x))
            return false;
        Cleanup c;
        if (!cleanup_of(node(operand).type, x.at, c))
            return false;
        c.vtt = subobject_vtt(operand);
        if (*why)
            return false;
        c.eh_only = true;
        made.append(c);
    }
    for (size_t i = made.size(); i-- > 0;)
        cleanups.append(made[i]);
    return true;
}

bool Emitter::member_initializations(SemanticIndex block)
{
    const SemanticNode &n = node(block);
    QualifiedType element;
    /* (a delegating constructor's is the one initialization, not a block:
       the whole object is destroyed if the body then throws) */
    if (n.kind != SemanticNode::Kind::Block) {
        if (!statement(block))
            return false;
        /* (a destructor's vptr store holds no constructed subobject) */
        if (!r.exceptions || a.entity_table[r.function].special !=
                                 Entity::SpecialMember::Constructor)
            return true;
        SemanticIndex initializes = {}, object = {};
        if (n.kind == SemanticNode::Kind::ExpressionStatement)
            initializes =
                n.as<SemanticNode::Kind::ExpressionStatement>().expression();
        if (initializes &&
            node(initializes).kind == SemanticNode::Kind::Construct)
            object =
                node(initializes).as<SemanticNode::Kind::Construct>().object();
        if (!object) {
            constructed_members = true;
            return true;
        }
        const SemanticNode &whole = node(initializes);
        if (!a.element_destructor(whole.type, element))
            return true;
        Address x;
        if (!address_of(object, x))
            return false;
        Cleanup c;
        cleanup_of(whole.type, x.at, c);
        /* (the destructor variant of the constructor's) */
        c.vtt = subobject_vtt(object);
        if (*why)
            return false;
        c.eh_only = true;
        cleanups.append(c);
        return true;
    }
    auto list = n.as<SemanticNode::Kind::Block>();
    NodeList items = a.semantics.nodes(list.statements_first());
    for (uint32_t i = 0; i < list.statements_count(); i++) {
        initializing_members = true;
        bool ok = statement(items[i]);
        initializing_members = false;
        if (!ok)
            return false;
        const SemanticNode &s = node(items[i]);
        if (!r.exceptions ||
            s.kind != SemanticNode::Kind::ExpressionStatement ||
            of_other_variant(s))
            continue;
        SemanticIndex expression =
            s.as<SemanticNode::Kind::ExpressionStatement>().expression();
        if (!expression)
            continue;
        const SemanticNode &e = node(expression);
        if ((e.kind != SemanticNode::Kind::Construct &&
             e.kind != SemanticNode::Kind::Assignment) ||
            !a.element_destructor(e.type, element))
            continue;
        SemanticIndex target = {};
        if (e.kind == SemanticNode::Kind::Construct)
            target = e.as<SemanticNode::Kind::Construct>().object();
        else
            target = e.as<SemanticNode::Kind::Assignment>().left();
        if (!target) {
            constructed_members = true;
            continue;
        }
        Address x;
        if (!address_of(target, x))
            return false;
        Cleanup c;
        cleanup_of(e.type, x.at, c);
        c.vtt = subobject_vtt(target);
        if (*why)
            return false;
        c.eh_only = true;
        cleanups.append(c);
    }
    return true;
}

/* [stmt.return]/2: the operand initializes the result object: the
   caller's (sret) or a temporary whose pieces are returned */
bool Emitter::return_named()
{
    if (named_flag)
        b->store({.address = named_flag, .scalar = Scalar::U8, .align = 1},
                 b->integer(vir::Type::I32, 0));
    if (!leave(0, false))
        return false;
    clear_pad_flag(named_flag);
    const Passing &p = result_argument.passing;
    std::array<Value, 4> pieces;
    if (p.kind == Passing::Kind::Registers)
        b->load_pieces(p, named_object.at, named_object.align, pieces.data());
    b->return_pieces(p, pieces.data());
    return true;
}

bool Emitter::return_object(SemanticIndex operand)
{
    const Passing &p = result_argument.passing;
    Address at;
    if (p.kind == Passing::Kind::Result)
        at = {.at = result_object, .align = align_of(result_argument.type)};
    else
        at = temporary_object(result_argument.type);
    if (!initialize(at, result_argument.type, operand))
        return false;
    if (!leave(0, false))
        return false;
    std::array<Value, 4> pieces;
    if (p.kind == Passing::Kind::Registers)
        b->load_pieces(p, at.at, at.align, pieces.data());
    b->return_pieces(p, pieces.data());
    return true;
}

/* the operands of a builtin's node: a call's arguments, or the list of a
   type-generic vector builtin (a VectorShuffle node) */
struct Operands {
    uint32_t first, count;
};

static Operands builtin_operands(const SemanticNode &n)
{
    if (n.kind == SemanticNode::Kind::Call) {
        auto call = n.as<SemanticNode::Kind::Call>();
        return {.first = call.arguments_first(),
                .count = call.arguments_count()};
    }
    auto shuffle = n.as<SemanticNode::Kind::VectorShuffle>();
    return {.first = shuffle.lanes_first(), .count = shuffle.lanes_count()};
}

/* [expr.new]: the allocation function's call, then the object's
   initialization in the memory it returned (skipped for a null pointer
   when the function may return one, /20) */
Value Emitter::stencil_call(const SemanticNode &n, const Stencil &s,
                            Optional<const Address &> into)
{
    const Operands operands = builtin_operands(n);
    auto rounded = [this](QualifiedType t) {
        return (a.size_of_type(t) + 15) & ~uint64_t{15};
    };
    NodeList items = a.semantics.nodes(operands.first);
    bool returns = !(record(n.type).kind == Type::Kind::Fundamental &&
                     record(n.type).fundamental == FundamentalType::Void);
    uint64_t result_size = 0;
    if (returns)
        result_size = rounded(n.type);
    uint64_t size = result_size;
    for (uint32_t i = 0; i < operands.count; i++)
        if (s.in_block & (1u << i))
            size += rounded(node(items[i]).type);
    if (!size)
        size = 16;
    Value block = b->slot(size, 16);
    uint64_t at = result_size;
    for (uint32_t i = 0; i < operands.count; i++) {
        if (!(s.in_block & (1u << i)))
            continue;
        QualifiedType t = node(items[i]).type;
        Value to = b->offset(block, static_cast<int64_t>(at));
        Scalar piece = Scalar::I64;
        if (in_memory(t)) {
            if (!initialize({.at = to, .align = 16}, t, items[i]))
                return {};
        } else if (scalar_of(t, piece)) {
            Value v = value(items[i]);
            if (!v)
                return {};
            b->store({.address = to, .scalar = piece, .align = 16}, v);
        } else {
            return refused("a builtin's argument of this type");
        }
        at += rounded(t);
    }
    b->stencil(s.record, block);
    if (!returns)
        return {};
    Scalar piece = Scalar::I64;
    if (!in_memory(n.type)) {
        if (!scalar_of(n.type, piece))
            return refused("a builtin's result of this type");
        return b->load({.address = block, .scalar = piece, .align = 16});
    }
    Address out;
    if (into)
        out = *into;
    else
        out = temporary_object(n.type);
    copy_object(out, {.at = block, .align = 16}, n.type);
    return out.at;
}

void Emitter::vector_operator(const Address &x, vir::Type type, uint32_t code,
                              const Address &first, const Address &second)
{
    Value l = b->load_vector(first.at, type, first.align);
    Value m = l;
    if (second.at.id != first.at.id)
        m = b->load_vector(second.at, type, second.align);
    b->store_vector(x.at, b->x86(type, l, m, code), x.align);
}

void Emitter::shuffled(const Address &x, const ::codegen::X86Shuffle &s,
                       const Address &first, const Address &second)
{
    std::array<Value, 2> v;
    for (size_t i = 0; i < 2; i++) {
        int from = s.first;
        if (i)
            from = s.second;
        if (from < 0) {
            v[1] = v[0];
            break;
        }
        const Address *at = &first;
        if (from)
            at = &second;
        v[i] = b->load_vector(at->at, vir::Type::I64x2, at->align);
        for (int k = 0; k < s.steps; k++)
            v[i] = b->x86(vir::Type::I64x2, v[i], v[i],
                          s.before[i][static_cast<size_t>(k)]);
    }
    b->store_vector(x.at, b->x86(vir::Type::I64x2, v[0], v[1], s.code),
                    x.align);
}

Value Emitter::operator_call(const SemanticNode &n,
                             const ::codegen::X86Operator &op,
                             Optional<const Address &> into)
{
    const Operands operands = builtin_operands(n);
    using Kind = ::codegen::X86Operator::Kind;
    NodeList items = a.semantics.nodes(operands.first);
    std::array<Address, 2> x;
    uint32_t vectors = op.operands;
    if (op.kind == Kind::Count)
        vectors = 1;
    for (uint32_t i = 0; i < vectors; i++)
        if (!materialize(items[i], x[i]))
            return {};
    if (vectors == 1)
        x[1] = x[0];
    Value count;
    if (op.kind == Kind::Count) {
        count = value(items[1]);
        if (!count)
            return {};
        count = b->low_lane(count);
    }
    if (op.kind == Kind::Scalar) {
        vir::Type from = integer_vector(a.size_of_type(node(items[0]).type));
        if (from == vir::Type::Void)
            return refused("an operator on this vector");
        Value l = b->load_vector(x[0].at, from, x[0].align);
        return b->x86(vir::Type::I32, l, l, op.code);
    }
    uint64_t bytes = a.size_of_type(n.type);
    Address out;
    if (into && into->align >= 8)
        out = *into;
    else
        out = temporary_object(n.type);
    vir::Type type = integer_vector(bytes);
    uint64_t step = bytes;
    if (type == vir::Type::Void) {
        type = vir::Type::I64x2;
        step = 16;
    }
    for (uint64_t at = 0; at < bytes; at += step) {
        auto part = [&](const Address &whole) {
            if (!at)
                return whole;
            return Address{.at = b->offset(whole.at, static_cast<int64_t>(at)),
                           .align = align_at(whole.align, at)};
        };
        Address to = part(out), first = part(x[0]);
        if (op.kind == Kind::Count) {
            Value l = b->load_vector(first.at, type, first.align);
            b->store_vector(to.at, b->x86(type, l, count, op.code), to.align);
            continue;
        }
        Address second = first;
        if (vectors > 1)
            second = part(x[1]);
        vector_operator(to, type, op.code, first, second);
    }
    if (into && into->at.id != out.at.id) {
        copy_object(*into, out, n.type);
        return into->at;
    }
    return out.at;
}

/* the template, the registers of the outputs (rax 0, rcx 1, rdx 2) in
   order, and how the one argument is passed */
struct X86Instruction {
    const char *name, *text;
    uint8_t arguments, outputs;
    /* the argument is a value whose address the template is given */
    bool by_address;
};

static constexpr std::array<X86Instruction, 13> x86_instructions = {{
    {.name = "_mm_pause",
     .text = "pause",
     .arguments = 0,
     .outputs = 0,
     .by_address = false},
    {.name = "_mm_lfence",
     .text = "lfence",
     .arguments = 0,
     .outputs = 0,
     .by_address = false},
    {.name = "_mm_mfence",
     .text = "mfence",
     .arguments = 0,
     .outputs = 0,
     .by_address = false},
    {.name = "_mm_sfence",
     .text = "sfence",
     .arguments = 0,
     .outputs = 0,
     .by_address = false},
    {.name = "_mm_clflush",
     .text = "clflush (%q0)",
     .arguments = 1,
     .outputs = 0,
     .by_address = false},
    {.name = "_m_prefetch",
     .text = "prefetcht0 (%q0)",
     .arguments = 1,
     .outputs = 0,
     .by_address = false},
    {.name = "_m_prefetchw",
     .text = "prefetchw (%q0)",
     .arguments = 1,
     .outputs = 0,
     .by_address = false},
    {.name = "_mm_setcsr",
     .text = "ldmxcsr (%q0)",
     .arguments = 1,
     .outputs = 0,
     .by_address = true},
    {.name = "_mm_getcsr",
     .text = "stmxcsr (%q0)",
     .arguments = 0,
     .outputs = 0,
     .by_address = true},
    {.name = "__rdtsc",
     .text = "rdtsc",
     .arguments = 0,
     .outputs = 2,
     .by_address = false},
    {.name = "__builtin_ia32_pause",
     .text = "pause",
     .arguments = 0,
     .outputs = 0,
     .by_address = false},
    {.name = "__builtin_ia32_rdtsc",
     .text = "rdtsc",
     .arguments = 0,
     .outputs = 2,
     .by_address = false},
    {.name = "__builtin_ia32_rdtscp",
     .text = "rdtscp",
     .arguments = 1,
     .outputs = 3,
     .by_address = false},
}};

bool Emitter::x86_instruction(const SemanticNode &n, const Name &name,
                              Value &out)
{
    const Operands operands = builtin_operands(n);
    Optional<const X86Instruction &> k;
    for (const X86Instruction &x : x86_instructions)
        if (name == x.name && operands.count == x.arguments)
            k = x;
    if (!k)
        return false;
    NodeList items = a.semantics.nodes(operands.first);
    /* (rax, rdx, then rdtscp's rcx) */
    constexpr std::array<uint32_t, 3> registers = {0, 2, 1};
    bool getcsr = k->by_address && !k->arguments;
    /* rdtscp's argument is stored to, not read by the template */
    bool input = (k->arguments && !k->outputs) || getcsr;
    Value held, argument_value;
    if (k->arguments) {
        argument_value = value(items[0]);
        if (!argument_value)
            return true;
        held = argument_value;
    }
    if (k->by_address) {
        held = b->slot(4, 4);
        if (!getcsr)
            b->store({.address = held, .scalar = Scalar::U32, .align = 4},
                     argument_value);
    }
    uint32_t statement = 0;
    if (!r.unit.machine_asm(k->text, k->outputs, input, &statement)) {
        refuse("an instruction of this target");
        return true;
    }
    OwnedArray<uint32_t> words;
    words.append(k->outputs);
    words.append(static_cast<uint32_t>(input));
    uint32_t clobbered = 0;
    for (uint32_t i = 0; i < k->outputs; i++) {
        words.append(i | registers[i] << 8);
        clobbered |= 1U << registers[i];
    }
    if (input) {
        words.append(0);
        words.append(held.id);
    }
    words.append(clobbered);
    words.append(0);
    vir::Type type = vir::Type::Void;
    if (k->outputs)
        type = vir::Type::Multi;
    Value made =
        b->inline_assembly(statement, words.data(), words.size(), type);
    if (getcsr)
        out = b->load({.address = held, .scalar = Scalar::U32, .align = 4});
    if (!k->outputs)
        return true;
    std::array<Value, 3> result;
    for (uint32_t i = 0; i < k->outputs; i++)
        result[i] = b->asm_result(made, vir::Type::I32, i);
    if (k->arguments)
        b->store({.address = argument_value, .scalar = Scalar::U32, .align = 4},
                 result[2]);
    Value low = b->convert(result[0], Scalar::U32, Scalar::U64);
    Value high = b->convert(result[1], Scalar::U32, Scalar::U64);
    out = b->binary(::codegen::gen::Binary::Or, low,
                    b->binary(::codegen::gen::Binary::Shl, high,
                              b->integer(vir::Type::I64, 32), false, false),
                    false, false);
    return true;
}

bool Emitter::blend_bytes(const SemanticNode &n, Optional<const Address &> into,
                          Value &out)
{
    const Operands operands = builtin_operands(n);
    uint32_t greater = 0;
    if (!::codegen::x64_operator_named("pcmpgtb", -1, &greater)) {
        refuse("an operator on this vector");
        return false;
    }
    NodeList items = a.semantics.nodes(operands.first);
    std::array<Address, 3> x;
    std::array<Value, 3> v;
    for (size_t i = 0; i < 3; i++) {
        if (!materialize(items[i], x[i]))
            return false;
        v[i] = b->load_vector(x[i].at, vir::Type::I64x2, x[i].align);
    }
    Address to;
    if (into)
        to = *into;
    else
        to = temporary_object(n.type);
    Value mask = b->x86(vir::Type::I64x2,
                        b->splat(b->integer(vir::Type::I64, 0)), v[2], greater);
    b->store_vector(to.at, b->bit_select(vir::Type::I64x2, mask, v[1], v[0]),
                    to.align);
    out = to.at;
    return true;
}

bool Emitter::x86_string_compare(const SemanticNode &n, const Name &whole,
                                 Optional<const Address &> into, Value &out)
{
    constexpr size_t prefix = sizeof("__builtin_ia32_pcmp") - 1;
    if (!whole.starts_with("__builtin_ia32_pcmp") ||
        (whole.length != 27 && whole.length != 28))
        return false;
    /* pcmp{i,e}str{i,m}128, and pcmp{i,e}stri{a,c,o,s,z}128 */
    const char *tail = whole.text + prefix;
    char length_kind = tail[0], result_kind = tail[4];
    if (whole.length == 28)
        result_kind = tail[5];
    if ((length_kind != 'i' && length_kind != 'e') ||
        strncmp(tail + 1, "str", 3) ||
        (whole.length == 27 && result_kind != 'i' && result_kind != 'm') ||
        (whole.length == 28 &&
         (tail[4] != 'i' || !strchr("acosz", result_kind))) ||
        memcmp(tail + whole.length - prefix - 3, "128", 3))
        return false;
    bool explicit_lengths = length_kind == 'e';
    const Operands operands = builtin_operands(n);
    NodeList items = a.semantics.nodes(operands.first);
    uint32_t count = 3, second_vector = 1, input_count = 2;
    if (explicit_lengths) {
        count = 5;
        second_vector = 2;
        input_count = 4;
    }
    uint64_t control = 0;
    if (operands.count != count || !small_constant(items[count - 1], control) ||
        control > 255)
        return refuse("a string compare of a control that is not a constant");
    Address first, second;
    if (!vector_operand(items[0], first) ||
        !vector_operand(items[second_vector], second))
        return true;
    std::array<Value, 2> lengths;
    if (explicit_lengths) {
        lengths[0] = value(items[1]);
        lengths[1] = value(items[3]);
        if (!lengths[0] || !lengths[1])
            return true;
    }
    std::array<char, 160> text = {};
    const char *flag = "";
    switch (result_kind) {
    case 'a':
        flag = "; seta %%al; movzbl %%al, %%eax";
        break;
    case 'c':
        flag = "; setb %%al; movzbl %%al, %%eax";
        break;
    case 'o':
        flag = "; seto %%al; movzbl %%al, %%eax";
        break;
    case 's':
        flag = "; sets %%al; movzbl %%al, %%eax";
        break;
    case 'z':
        flag = "; sete %%al; movzbl %%al, %%eax";
        break;
    default:
        break;
    }
    char instruction = 'i';
    if (result_kind == 'm')
        instruction = 'm';
    snprintf(text.data(), text.size(), "pcmp%cstr%c $%u, %%%%xmm1, %%%%xmm0%s",
             length_kind, instruction, static_cast<unsigned>(control), flag);
    uint32_t statement = 0;
    /* (operand 0 is the result, a vector for the mask forms, then the
       vectors, then the lengths) */
    uint32_t vector_mask = 1U << 1 | 1U << 2;
    if (result_kind == 'm')
        vector_mask |= 1U;
    if (!r.unit.plain_asm(text.data(), input_count, vector_mask, &statement)) {
        refuse("an instruction of this target");
        return true;
    }
    /* (rax 0, rcx 1, rdx 2; a vector register is 1 << 6 | number) */
    constexpr uint32_t rax = 0, rcx = 1, rdx = 2, vector_register = 1U << 6;
    /* (SPEC-vir.md 8.6's descriptor kinds: 0 a register, 4 a vector one) */
    constexpr uint32_t general = 0, vector_kind = 4;
    auto descriptor = [](uint32_t i, uint32_t reg, uint32_t kind) {
        return i | reg << 8 | kind << 16;
    };
    bool mask = result_kind == 'm';
    uint32_t result_register = rcx;
    if (strchr("acosz", result_kind))
        result_register = rax;
    Value held_first = b->load_vector(first.at, vir::Type::I64x2, first.align);
    Value held_second =
        b->load_vector(second.at, vir::Type::I64x2, second.align);
    OwnedArray<uint32_t> words;
    words.append(1);
    words.append(input_count);
    if (mask)
        words.append(descriptor(0, vector_register, vector_kind));
    else
        words.append(descriptor(0, result_register, general));
    words.append(descriptor(1, vector_register, vector_kind));
    words.append(held_first.id);
    words.append(descriptor(2, vector_register | 1, vector_kind));
    words.append(held_second.id);
    uint32_t clobbered = 0, clobbered_vector = 0;
    if (explicit_lengths) {
        words.append(descriptor(3, rax, general));
        words.append(lengths[0].id);
        words.append(descriptor(4, rdx, general));
        words.append(lengths[1].id);
        clobbered |= 1U << rdx;
    }
    if (mask)
        clobbered_vector |= 1U;
    else
        clobbered |= 1U << result_register;
    clobbered |= 1U << rax;
    words.append(clobbered);
    words.append(clobbered_vector);
    vir::Type type = vir::Type::I32;
    if (mask)
        type = vir::Type::I64x2;
    Value made =
        b->inline_assembly(statement, words.data(), words.size(), type);
    if (!mask) {
        out = made;
        return true;
    }
    Address to;
    if (into)
        to = *into;
    else
        to = temporary_object(n.type);
    b->store_vector(to.at, made, to.align);
    out = to.at;
    return true;
}

bool Emitter::x86_lanes(const SemanticNode &n, const Name &whole,
                        Optional<const Address &> into, Value &out)
{
    const Operands operands = builtin_operands(n);
    constexpr size_t prefix = sizeof("__builtin_ia32_") - 1;
    if (!whole.starts_with("__builtin_ia32_"))
        return false;
    Name name = {.text = whole.text + prefix, .length = whole.length - prefix};
    bool extract = name.starts_with("vec_ext_");
    bool insert = name.starts_with("vec_set_");
    bool dword = name == "pshufd", low = name == "pshuflw";
    bool high = name == "pshufhw", two = name == "shufps";
    bool left_bytes = name == "pslldqi128_byteshift";
    bool right_bytes = name == "psrldqi128_byteshift";
    bool to_int = name == "cvttps2dq" || name == "cvttpd2dq";
    bool left =
        name == "psllwi128" || name == "pslldi128" || name == "psllqi128";
    bool right =
        name == "psrlwi128" || name == "psrldi128" || name == "psrlqi128";
    bool arithmetic = name == "psrawi128" || name == "psradi128";
    bool largest = name == "maxps", smallest = name == "minps";
    bool not_le = name == "cmpnleps", undefined = name == "undef128";
    if (name == "emms")
        return true;
    if (!(extract || insert || dword || low || high || two || left_bytes ||
          right_bytes || to_int || left || right || arithmetic || largest ||
          smallest || not_le || undefined))
        return false;
    NodeList items = a.semantics.nodes(operands.first);
    auto fail = [this] {
        refuse("an operator on this vector");
        return false;
    };
    /* the vector operands, and the immediate or count that follows them */
    std::array<Address, 2> x;
    uint32_t vectors = 0;
    while (vectors < operands.count && vectors < 2 &&
           vector(node(items[vectors]).type)) {
        if (!materialize(items[vectors], x[vectors]))
            return false;
        vectors++;
    }
    uint64_t immediate = 0;
    bool needs_immediate = extract || insert || dword || low || high || two ||
                           left_bytes || right_bytes;
    if (needs_immediate) {
        const SemanticNode &last = node(items[operands.count - 1]);
        if (last.evaluation != Constness::Constant)
            return fail();
        immediate = last.value;
    }
    QualifiedType t = n.type;
    if (vectors)
        t = node(items[0]).type;
    Scalar s = Scalar::U8;
    if (!undefined && !scalar_of(record(t).operand, s))
        return fail();
    if (extract) {
        out = load_lane(x[0], s, immediate & (record(t).bound - 1));
        return true;
    }
    QualifiedType result = n.type;
    Address to;
    if (into)
        to = *into;
    else
        to = temporary_object(result);
    out = to.at;
    auto put = [&](uint64_t i, Scalar as, Value v) {
        uint64_t at = i * ::codegen::gen::scalar_size(as);
        b->store({.address = b->offset(to.at, static_cast<int64_t>(at)),
                  .scalar = as,
                  .align = align_at(to.align, at)},
                 v);
    };
    if (undefined) {
        for (uint64_t i = 0; i < 2; i++)
            put(i, Scalar::U64, b->integer(vir::Type::I64, 0));
        return true;
    }
    uint64_t lanes = record(t).bound;
    if (to_int) {
        /* (cvttpd2dq: the upper two lanes are zero) */
        for (uint64_t i = 0; i < 4; i++) {
            if (i >= lanes) {
                put(i, Scalar::I32, b->integer(vir::Type::I32, 0));
                continue;
            }
            /* out of range or NaN: the integer indefinite value */
            Value v = load_lane(x[0], s, i);
            vir::Type from = ::codegen::gen::scalar_type(s);
            double below = -2147483904.0;
            if (s == Scalar::F64)
                below = -2147483649.0;
            Value above_low =
                b->compare(Compare::Gt, v, b->floating(from, below), true);
            Value under_high = b->compare(
                Compare::Lt, v, b->floating(from, 2147483648.0), true);
            Value in = b->binary(::codegen::gen::Binary::And, above_low,
                                 under_high, false, false);
            put(i, Scalar::I32,
                choose(in, b->convert(v, s, Scalar::I32),
                       b->integer(vir::Type::I32, INT32_MIN)));
        }
        return true;
    }
    if (left || right || arithmetic) {
        uint64_t width = uint64_t{8} * ::codegen::gen::scalar_size(s);
        Scalar as = Scalar::U16;
        if (width == 32)
            as = Scalar::U32;
        else if (width == 64)
            as = Scalar::U64;
        if (arithmetic && width == 16)
            as = Scalar::I16;
        else if (arithmetic)
            as = Scalar::I32;
        {
            const SemanticNode &c = node(items[1]);
            const char *mnemonic = "psllw";
            static constexpr std::array<std::array<const char *, 3>, 3> shifts =
                {{{"psllw", "pslld", "psllq"},
                  {"psrlw", "psrld", "psrlq"},
                  {"psraw", "psrad", "psrad"}}};
            size_t kind = 0;
            if (right)
                kind = 1;
            if (arithmetic)
                kind = 2;
            size_t lane = 0;
            if (width == 32)
                lane = 1;
            else if (width == 64)
                lane = 2;
            mnemonic = shifts[kind][lane];
            int constant_count = -1;
            if (c.evaluation == Constness::Constant) {
                constant_count = 255;
                if (c.value < 255)
                    constant_count = static_cast<int>(c.value);
            }
            uint32_t code = 0;
            if (::codegen::x64_operator_named(mnemonic, constant_count,
                                              &code) &&
                to.align >= 8) {
                Value v = b->load_vector(x[0].at, vir::Type::I64x2, x[0].align);
                Value second = v;
                if (constant_count < 0) {
                    Value amount = value(items[1]);
                    if (!amount)
                        return false;
                    second = b->low_lane(amount);
                }
                b->store_vector(
                    to.at, b->x86(vir::Type::I64x2, v, second, code), to.align);
                return true;
            }
        }
        Value count = value(items[1]);
        if (!count)
            return false;
        Value over = b->compare(
            Compare::Gt, count,
            b->integer(vir::Type::I32, static_cast<int64_t>(width - 1)), false);
        if (arithmetic)
            count = choose(
                over,
                b->integer(vir::Type::I32, static_cast<int64_t>(width - 1)),
                count);
        Value amount = b->convert(count, Scalar::U32, as);
        for (uint64_t i = 0; i < lanes; i++) {
            Value v = load_lane(x[0], as, i);
            auto op = ::codegen::gen::Binary::Shr;
            if (left)
                op = ::codegen::gen::Binary::Shl;
            v = b->binary(op, v, amount, arithmetic, false);
            if (!arithmetic)
                v = choose(over, b->integer(::codegen::gen::scalar_type(as), 0),
                           v);
            put(i, as, v);
        }
        return true;
    }
    if (largest || smallest || not_le) {
        Compare c = Compare::Gt;
        if (smallest)
            c = Compare::Lt;
        else if (not_le)
            c = Compare::Le;
        for (uint64_t i = 0; i < lanes; i++) {
            Value p = load_lane(x[0], s, i), q = load_lane(x[1], s, i);
            Value truth_value = b->compare(c, p, q, true);
            if (not_le)
                put(i, Scalar::I32,
                    b->binary(::codegen::gen::Binary::Xor,
                              lane_mask(truth_value, Scalar::I32),
                              b->integer(vir::Type::I32, -1), false, false));
            else {
                Value first_bits = b->bitcast(p, vir::Type::I32);
                Value second_bits = b->bitcast(q, vir::Type::I32);
                put(i, Scalar::I32,
                    choose(truth_value, first_bits, second_bits));
            }
        }
        return true;
    }
    if (left_bytes || right_bytes) {
        uint64_t by = immediate & 0xff;
        for (uint64_t i = 0; i < 16; i++) {
            Value v = b->integer(vir::Type::I32, 0);
            if (left_bytes && i >= by)
                v = load_lane(x[0], Scalar::U8, i - by);
            else if (right_bytes && i + by < 16)
                v = load_lane(x[0], Scalar::U8, i + by);
            put(i, Scalar::U8, v);
        }
        return true;
    }
    Value inserted;
    if (insert) {
        inserted = value(items[1]);
        if (!inserted)
            return false;
    }
    for (uint64_t i = 0; i < lanes; i++) {
        const Address *source = &x[0];
        uint64_t from = i;
        if (dword || (low && i < 4))
            from = immediate >> (2 * i) & 3;
        else if (high && i >= 4)
            from = 4 + (immediate >> (2 * (i - 4)) & 3);
        else if (two) {
            from = immediate >> (2 * i) & 3;
            if (i >= 2)
                source = &x[1];
        }
        if (insert && i == (immediate & (lanes - 1)))
            put(i, s, inserted);
        else
            put(i, s, load_lane(*source, s, from));
    }
    return true;
}

bool Emitter::save_placement(const SemanticNode &call)
{
    auto arguments = call.as<SemanticNode::Kind::Call>();
    NodeList passed = a.semantics.nodes(arguments.arguments_first());
    OwnedArray<Saved> kept;
    auto mark = cleanups.size();
    /* (every argument's form first: none may be evaluated if one cannot be
       kept, or the call would evaluate it again) */
    for (size_t i = 1; i < passed.size(); i++) {
        const SemanticNode &item = node(a.placement_argument_saved(passed[i]));
        Scalar s = Scalar::I64;
        if (item.category == ValueCategory::Prvalue &&
            !scalar_of(item.type, s) &&
            record(item.type).kind != Type::Kind::ClassType)
            return false;
    }
    for (size_t i = 1; i < passed.size(); i++) {
        Saved x = {.node = a.placement_argument_saved(passed[i])};
        const SemanticNode &item = node(x.node);
        Scalar s = Scalar::I64;
        if (item.category != ValueCategory::Prvalue) {
            if (!address_of(x.node, x.address))
                return false;
        } else if (record(item.type).kind == Type::Kind::ClassType &&
                   !scalar_of(item.type, s)) {
            /* a class by value: made once into a temporary, which the
               call and the pad copy from */
            x.address = temporary_object(item.type);
            if (!initialize(x.address, item.type, x.node))
                return false;
            /* (destroyed if a later argument throws; the call's own
               arguments are copies of it) */
            if (a.destroyed_by_callee(item.type)) {
                Cleanup c;
                if (cleanup_of(item.type, x.address.at, c)) {
                    c.eh_only = true;
                    cleanups.append(c);
                }
            } else {
                /* ([expr.new]/28: the same object goes to both calls,
                   destroyed with the full-expression) */
                if (!can_destroy_temporary(item.type))
                    return false;
                temporary_made(item.type, x.address.at);
            }
        } else {
            scalar_of(item.type, s);
            x.value = value(x.node);
            if (!x.value)
                return false;
        }
        kept.append(x);
    }
    forget(mark, [](const Cleanup &c) { return c.eh_only; });
    saved_first = saved.size();
    saved_count = kept.size();
    for (const Saved &x : kept)
        saved.append(x);
    return true;
}

Value Emitter::new_object(const SemanticNode &n)
{
    auto created = n.as<SemanticNode::Kind::NewObject>();
    Counted conditionally(branches);
    if (created.element_count())
        return new_array(n);
    /* [expr.new]/28: with exceptions, the arguments a placement
       deallocation function is passed too, kept first */
    uint32_t first = saved_first, count = saved_count;
    bool kept = false;
    if (r.exceptions && created.deallocation() && created.initialization() &&
        node(created.allocation()).kind == SemanticNode::Kind::Call &&
        a.semantics
                .items(node(created.allocation())
                           .as<SemanticNode::Kind::Call>()
                           .arguments_first())
                .size() > 1) {
        kept = save_placement(node(created.allocation()));
        if (!kept && *why)
            return {};
    }
    uint32_t own_first = saved_first, own_count = saved_count;
    Value memory = value(created.allocation());
    saved_first = first;
    saved_count = count;
    if (!kept)
        own_count = 0;
    if (!memory)
        return {};
    if (!created.initialization())
        return memory;
    QualifiedType object = record(n.type).operand;
    Label done = b->label();
    if (created.may_return_null()) {
        Label initialize_label = b->label();
        b->branch_if(truth(memory, Scalar::Ptr), initialize_label, done);
        b->place(initialize_label);
    }
    Value outer = allocated;
    allocated = memory;
    /* without a deallocation function nothing is freed; one that takes
       placement arguments: not built yet */
    bool freed(created.deallocation()), placed = false;
    if (freed) {
        const SemanticNode &call = node(created.allocation());
        placed =
            call.kind != SemanticNode::Kind::Call ||
            a.semantics
                    .nodes(
                        call.as<SemanticNode::Kind::Call>().arguments_first())
                    .size() > 1;
    }
    if (kept)
        placed = false;
    if (placed)
        allocations++;
    auto mark = cleanups.size();
    if (freed && !placed)
        cleanups.append({.object = memory,
                         .destructor = {},
                         .deallocation = created.deallocation(),
                         .saved_first = own_first,
                         .saved_count = own_count,
                         .eh_only = true});
    bool built = false;
    const SemanticNode &init = node(created.initialization());
    if (init.kind == SemanticNode::Kind::Construct &&
        init.as<SemanticNode::Kind::Construct>().object())
        built = discard(created.initialization());
    else
        built = initialize({.at = memory, .align = align_of(object)}, object,
                           created.initialization());
    if (placed)
        allocations--;
    forget(mark, [](const Cleanup &c) { return c.eh_only; });
    allocated = outer;
    if (!built)
        return {};
    if (!b->is_terminated())
        b->branch(done);
    b->place(done);
    return memory;
}

/* [expr.delete]: nothing for a null pointer; else the destructor, then
   the deallocation function */
bool Emitter::delete_object(const SemanticNode &n)
{
    auto deleted = n.as<SemanticNode::Kind::DeleteObject>();
    if (deleted.cookie())
        return delete_array(n);
    Value p = value(deleted.operand());
    if (!p)
        return false;
    Label work = b->label(), done = b->label();
    b->branch_if(truth(p, Scalar::Ptr), work, done);
    b->place(work);
    Value outer = allocated;
    allocated = p;
    bool ok = true;
    if (deleted.virtual_destructor() == 1) {
        /* [expr.delete]/3, [abi:vtable-components]: the deleting destructor,
           in the slot after the complete object one, destroys and
           deallocates the most derived object */
        const Entity &d =
            a.entity_table[node(deleted.destruction()).entity_b()];
        auto slot = static_cast<int64_t>(d.details().vtable_slot) + 1;
        call_symbol(virtual_callee(p, slot), d.type, function_cannot_throw(d),
                    p, {});
        ok = !*why;
    } else if (deleted.virtual_destructor() == 2) {
        /* ::delete: the complete object destructor through the table, then
           the global deallocation function on the most derived object,
           whose offset to top is read first */
        const Entity &d =
            a.entity_table[node(deleted.destruction()).entity_b()];
        {
            Value table =
                b->load({.address = p, .scalar = Scalar::Ptr, .align = 8});
            Value top = b->load({.address = b->offset(table, -16),
                                 .scalar = Scalar::I64,
                                 .align = 8});
            Value whole = b->offset(p, top);
            auto slot = static_cast<int64_t>(d.details().vtable_slot);
            /* [expr.delete]/7: freed when the destructor throws too */
            auto mark = cleanups.size();
            if (deleted.deallocation() && !function_cannot_throw(d))
                cleanups.append({.object = whole,
                                 .destructor = {},
                                 .deallocation = deleted.deallocation(),
                                 .eh_only = true});
            call_symbol(virtual_callee(p, slot), d.type,
                        function_cannot_throw(d), p, {});
            cleanups.resize(mark);
            allocated = whole;
            ok = !*why &&
                 (!deleted.deallocation() || discard(deleted.deallocation()));
        }
    } else {
        auto mark = cleanups.size();
        if (deleted.destruction() && deleted.deallocation())
            cleanups.append({.object = p,
                             .destructor = {},
                             .deallocation = deleted.deallocation(),
                             .eh_only = true});
        ok = !deleted.destruction() || discard(deleted.destruction());
        cleanups.resize(mark);
        ok = ok && (!deleted.deallocation() || discard(deleted.deallocation()));
    }
    allocated = outer;
    if (!ok)
        return false;
    if (!b->is_terminated())
        b->branch(done);
    b->place(done);
    return true;
}

/* [expr.delete]/6-7, [abi:array-cookies]: the count read from the cookie
   before the elements, which are destroyed last first, then the
   deallocation of the whole (a destructor that may throw is refused: no
   pad for the other elements yet) */
bool Emitter::delete_array(const SemanticNode &n)
{
    auto deleted = n.as<SemanticNode::Kind::DeleteObject>();
    QualifiedType element = record(deleted.allocated()).operand;
    QualifiedType destroyed;
    EntityIndex destructor =
        a.index_of(a.element_destructor(element, destroyed));
    bool throwing = r.exceptions && destructor &&
                    !function_cannot_throw(a.entity_table[destructor]);
    Value p = value(deleted.operand());
    if (!p)
        return false;
    Label work = b->label(), done = b->label();
    b->branch_if(truth(p, Scalar::Ptr), work, done);
    b->place(work);
    Value raw = b->offset(p, -static_cast<int64_t>(deleted.cookie()));
    /* (Apple's: the element's size first) */
    Value at_count = raw;
    if (r.target == vir::Target::A64Darwin)
        at_count = b->offset(raw, 8);
    Value count =
        b->load({.address = at_count, .scalar = Scalar::I64, .align = 8});
    Value outer = allocated, outer_count = array_count;
    if (throwing) {
        /* [except.ctor]/3, [expr.delete]/7: the elements before the one
           that threw are destroyed, and the storage freed, by a pad */
        uint64_t step = a.size_of_type(destroyed);
        Value left = b->slot(8, 8);
        Place counter = {.address = left, .scalar = Scalar::I64, .align = 8};
        b->store(counter, count);
        auto mark = cleanups.size();
        if (deleted.deallocation())
            cleanups.append({.object = raw,
                             .destructor = {},
                             .deallocation = deleted.deallocation(),
                             .elements = count,
                             .eh_only = true});
        cleanups.append({.object = p,
                         .destructor = destructor,
                         .step = step,
                         .built = left,
                         .eh_only = true});
        Label pad;
        bool padded = unwind_pad(pad);
        Label head = b->label(), body = b->label(), end = b->label();
        b->place(head);
        b->branch_if(b->compare(Compare::Ne, b->load(counter), word(0), false),
                     body, end);
        b->place(body);
        Value i = op(Binary::Sub, b->load(counter), word(1));
        b->store(counter, i);
        if (!padded) {
            cleanups.resize(mark);
            return refuse("a destructor that may throw");
        }
        cleanup_pad = pad;
        cleanup_pad_set = true;
        bool ok = destroy(b->offset(p, op(Binary::Mul, i, word(step))),
                          destructor, {});
        cleanup_pad_set = false;
        cleanups.resize(mark);
        if (!ok)
            return false;
        b->branch(head);
        b->place(end);
    } else if (deleted.destruction() &&
               !each_element(p, count, a.size_of_type(element), true,
                             [&](Value at) {
                                 allocated = at;
                                 return discard(deleted.destruction());
                             }))
        return false;
    allocated = raw;
    array_count = count;
    bool ok = !deleted.deallocation() || discard(deleted.deallocation());
    allocated = outer;
    array_count = outer_count;
    if (!ok)
        return false;
    if (!b->is_terminated())
        b->branch(done);
    b->place(done);
    return true;
}

/* [expr.new]/9: the elements' bytes and the cookie's, all ones when they do
   not fit, as clang passes */
Value Emitter::array_size(const SemanticNode &n)
{
    auto sized = n.as<SemanticNode::Kind::ArraySize>();
    Scalar s = Scalar::I64;
    if (!scalar_of(node(sized.elements()).type, s))
        return refused("an array size of what is not an integer");
    Value count = value(sized.elements());
    if (!count)
        return {};
    count = b->convert(count, s, Scalar::U64);
    if (sized.element_size() == 1 && !sized.cookie())
        return count;
    Place size = {.address = b->slot(8, 8), .scalar = Scalar::U64, .align = 8};
    b->store(size, word(UINT64_MAX));
    Label fits = b->label(), done = b->label();
    b->branch_if(
        b->compare(Compare::Gt, count,
                   word((UINT64_MAX - sized.cookie()) / sized.element_size()),
                   false),
        done, fits);
    b->place(fits);
    Value bytes = op(Binary::Mul, count, word(sized.element_size()));
    b->store(size, op(Binary::Add, bytes, word(sized.cookie())));
    b->branch(done);
    b->place(done);
    return b->load(size);
}

/* [dcl.init] of the count elements of a new-expression's array */
bool Emitter::new_elements(const SemanticNode &n, QualifiedType element,
                           Value first, Value count)
{
    auto created = n.as<SemanticNode::Kind::NewObject>();
    const SemanticNode &init = node(created.initialization());
    uint64_t size = a.size_of_type(element);
    uint32_t align = align_of(element);
    if (init.kind == SemanticNode::Kind::Zero ||
        init.kind == SemanticNode::Kind::InitializerList) {
        if (a.holds_data_member_pointer(element))
            return refuse("a zero-initialized pointer to data member");
        SymbolIndex memset_symbol = r.unit.memset_symbol();
        if (!memset_symbol)
            return refuse("no memset");
        Signature clear;
        clear.result(Scalar::Ptr);
        clear.parameter(Scalar::Ptr);
        clear.parameter(Scalar::I32);
        clear.parameter(Scalar::U64);
        const std::array<Value, 3> arguments = {
            first, b->to_piece(b->integer(vir::Type::I32, 0), Scalar::I32),
            op(Binary::Mul, count, word(size))};
        b->call(b->symbol_address(memset_symbol.index), clear, arguments.data(),
                3, Scalar::Ptr, true);
        /* the listed elements in order, the rest zero */
        if (init.kind == SemanticNode::Kind::InitializerList)
            return initialize({.at = first, .align = align}, init.type,
                              created.initialization());
        return true;
    }
    if (init.kind != SemanticNode::Kind::Construct ||
        !init.as<SemanticNode::Kind::Construct>().object())
        return refuse("a new array's initializer of this form");
    /* the elements before the one being constructed, destroyed if it
       throws ([except.ctor]/3) */
    Cleanup so_far;
    bool destructible = cleanup_of(element, first, so_far);
    if (destructible) {
        /* (the front end refuses an allocated type that is an array) */
        if (so_far.step)
            return refuse("a new array of arrays");
        so_far.step = size;
        so_far.built = b->slot(8, 8);
        so_far.eh_only = true;
    }
    Place held = {.address = so_far.built, .scalar = Scalar::I64, .align = 8};
    if (destructible)
        b->store(held, word(0));
    return each_element(first, count, size, false, [&](Value at) {
        allocated = at;
        auto mark = cleanups.size();
        if (destructible) {
            cleanups.append(so_far);
        }
        FullExpression each(*this);
        bool ok = discard(created.initialization()) && each.end();
        forget(mark, [](const Cleanup &c) { return c.eh_only; });
        if (ok && destructible)
            b->store(held, op(Binary::Add, b->load(held), word(1)));
        return ok;
    });
}

/* [expr.new]/22, [abi:array-cookies]: the count, the allocation, the cookie
   before the elements, then their initialization (skipped for a null
   pointer, /20) */
Value Emitter::new_array(const SemanticNode &n)
{
    auto created = n.as<SemanticNode::Kind::NewObject>();
    QualifiedType element = record(n.type).operand;
    Scalar s = Scalar::I64;
    if (!scalar_of(node(created.element_count()).type, s))
        return refused("an array size of what is not an integer");
    Value count = value(created.element_count());
    if (!count)
        return {};
    count = b->convert(count, s, Scalar::U64);
    Value outer = allocated, outer_count = array_count;
    array_count = count;
    /* [expr.new]/28: a placement deallocation function's arguments, kept */
    uint32_t kept_first = saved_first, kept_count = saved_count;
    bool kept = false;
    if (r.exceptions && created.deallocation() && created.initialization() &&
        node(created.allocation()).kind == SemanticNode::Kind::Call &&
        a.semantics
                .items(node(created.allocation())
                           .as<SemanticNode::Kind::Call>()
                           .arguments_first())
                .size() > 1) {
        kept = save_placement(node(created.allocation()));
        if (!kept && *why)
            return {};
    }
    uint32_t own_first = saved_first, own_count = 0;
    if (kept)
        own_count = saved_count;
    Value raw = value(created.allocation());
    saved_first = kept_first;
    saved_count = kept_count;
    if (!raw)
        return {};
    Place result = {
        .address = b->slot(8, 8), .scalar = Scalar::Ptr, .align = 8};
    b->store(result, raw);
    Label done = b->label();
    if (created.may_return_null()) {
        Label made = b->label();
        b->branch_if(truth(raw, Scalar::Ptr), made, done);
        b->place(made);
    }
    Value first = raw;
    if (created.cookie()) {
        Value at_count = raw;
        if (r.target == vir::Target::A64Darwin) {
            b->store({.address = raw, .scalar = Scalar::I64, .align = 8},
                     word(a.size_of_type(element)));
            at_count = b->offset(raw, 8);
        }
        b->store({.address = at_count, .scalar = Scalar::I64, .align = 8},
                 count);
        first = b->offset(raw, static_cast<int64_t>(created.cookie()));
        b->store(result, first);
    }
    if (created.initialization()) {
        /* [expr.new]/25: the elements built are destroyed and the storage
           freed if one's construction throws; with a placement
           deallocation function: not built yet */
        bool freed(created.deallocation()), simple = false;
        if (freed) {
            const SemanticNode &call = node(created.allocation());
            simple = call.kind == SemanticNode::Kind::Call &&
                     a.semantics
                             .nodes(call.as<SemanticNode::Kind::Call>()
                                        .arguments_first())
                             .size() == 1;
        }
        auto mark = cleanups.size();
        if (simple || (freed && kept))
            cleanups.append({.object = raw,
                             .destructor = {},
                             .deallocation = created.deallocation(),
                             .saved_first = own_first,
                             .saved_count = own_count,
                             .elements = count,
                             .eh_only = true});
        if (kept)
            simple = true;
        uint32_t spare = 0;
        uint32_t *unfreed = &spare;
        if (freed && !simple)
            unfreed = &allocations;
        Counted guarded(*unfreed);
        bool built = new_elements(n, element, first, count);
        forget(mark, [](const Cleanup &c) { return c.eh_only; });
        if (!built)
            return {};
    }
    allocated = outer;
    array_count = outer_count;
    if (!b->is_terminated())
        b->branch(done);
    b->place(done);
    return b->load(result);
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
static vir::Type asm_lanes(Scalar element)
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

/* an input's value in a register or an immediate constraint's constant */
bool Emitter::asm_constant(SemanticIndex index, int64_t &out) const
{
    const SemanticNode &n = node(index);
    Scalar s = Scalar::I64;
    if (!scalar_of(n.type, s) || s == Scalar::Ptr ||
        ::codegen::gen::scalar_is_float(s))
        return false;
    if (n.category == ValueCategory::Prvalue) {
        out = static_cast<int64_t>(n.value);
        return n.evaluation == Constness::Constant;
    }
    if (n.kind != SemanticNode::Kind::Entity)
        return false;
    const Entity &v = a.entity_table[n.entity_a()];
    /* (a reference's entity keeps no value of the object it is bound to) */
    QualifiedType referee;
    if (v.kind != Entity::Kind::Variable || v.usable != Constness::Constant ||
        referee_of(v.type, referee))
        return false;
    out = static_cast<int64_t>(v.value);
    return true;
}

/* the type of operand o in a general or vector register, and where it is
   (an output) or its value */
bool Emitter::asm_register_operand(SemanticIndex index, AsmOperand &made)
{
    QualifiedType t = node(index).type;
    bool glvalue = node(index).category != ValueCategory::Prvalue;
    bool in_vector = made.kind == AsmKind::VectorRegister;
    bool read = !made.output || made.in_out;
    Scalar s = Scalar::I64;
    if (vector(t)) {
        if (!in_vector || a.size_of_type(t) != 16 ||
            !scalar_of(record(t).operand, s))
            return refuse("an asm register operand of this type");
        made.whole = true;
        made.type = asm_lanes(s);
        Address x;
        if (glvalue) {
            if (!address_of(index, x))
                return false;
        } else if (!vector_operand(index, x)) {
            return false;
        }
        made.place = {.address = x.at, .scalar = Scalar::I8, .align = x.align};
        if (read)
            made.value = b->load_vector(x.at, made.type, x.align);
        return true;
    }
    uint64_t size = a.size_of_type(t);
    bool bytes = record(t).kind == Type::Kind::ClassType;
    bool floating =
        !bytes && scalar_of(t, s) && ::codegen::gen::scalar_is_float(s);
    if (in_vector && !floating)
        return refuse("an asm vector register operand of this type");
    if (!in_vector && (bytes || floating)) {
        /* (a small class or a float in a general register: its bytes) */
        Address x;
        if (size == 1)
            s = Scalar::U8;
        else if (size == 2)
            s = Scalar::U16;
        else if (size == 4)
            s = Scalar::U32;
        else if (size == 8)
            s = Scalar::U64;
        else
            return refuse("an asm register operand of this type");
        if (glvalue) {
            if (!address_of(index, x))
                return false;
        } else if (!materialize(index, x)) {
            return false;
        }
        made.place = {.address = x.at, .scalar = s, .align = x.align};
        if (read)
            made.value = b->load(made.place);
    } else {
        if (!scalar_of(t, s))
            return refuse("an asm register operand of this type");
        int64_t constant_value = 0;
        if (made.output) {
            if (!place(index, made.place))
                return false;
            if (made.in_out)
                made.value = b->load(made.place);
        } else if (glvalue && asm_constant(index, constant_value)) {
            made.value = constant(s, static_cast<uint64_t>(constant_value));
        } else if (glvalue) {
            Place from;
            if (!place(index, from))
                return false;
            made.value = b->load(from);
        } else {
            made.value = value(index);
        }
        if (read && !made.value)
            return false;
    }
    made.scalar = s;
    made.type = ::codegen::gen::scalar_type(s);
    return true;
}

/* [ext:gnu_asm_statements] operands in a general or vector register, in
   memory or a constant, and asm goto: the registers are fixed here, as
   codegen/vir/lower-asm.cpp does for C.  Anything else is refused. */
bool Emitter::asm_statement(const SemanticNode &n)
{
    auto assembled = n.as<SemanticNode::Kind::GnuAsmStatement>();
    uint32_t statement = 0;
    if (!r.unit.asm_statement(n, &statement))
        return refuse("an asm statement without a record");
    auto label_count = assembled.flags() >> 8;
    if (label_count && !jump_allowed())
        return false;
    bool x64 = r.target == vir::Target::X8664linux;
    std::array<char, 32> text = {};
    uint32_t clobbered = 0, clobbered_vector = 0;
    CheckedSpan<const uint32_t> clobbers =
        a.semantics.items(assembled.clobbers_first());
    for (uint32_t i = 0; i < assembled.clobbers_count(); i++) {
        if (!asm_string(TokenIndex{clobbers[i]}, text.data(), text.size()) ||
            !::codegen::gen::asm_clobber(r.target, text.data(), clobbered,
                                         clobbered_vector))
            return refuse("an asm clobber of this register");
        /* (an asm here has no unwind edge) */
        if (r.exceptions && !strcmp(text.data(), "unwind"))
            return refuse("an asm that may unwind");
    }
    NodeList items = a.semantics.nodes(assembled.operands_first());
    OwnedArray<AsmOperand> operands;
    /* the registers the operands take, in lower-asm.cpp's order */
    static constexpr std::array<uint8_t, 11> x64_order = {0, 1, 2,  6,  7, 8,
                                                          9, 3, 13, 14, 15};
    static constexpr std::array<uint8_t, 23> vector_order = {
        16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27,
        28, 29, 30, 0,  1,  2,  3,  4,  5,  6,  7};
    uint32_t used = clobbered;
    /* (v8-v15 are callee-saved, xmm14 and xmm15 the lowering's) */
    uint32_t used_vector = clobbered_vector | 0xff00U;
    if (x64)
        used_vector = clobbered_vector | 0xc000U;
    /* an input may be in the register of an output written at the end (no
       & or +): the registers taken as outputs and as inputs */
    uint32_t written = 0, read = 0;
    const char *registers = "rpg", *memory = "mQog", *vectors = "wxy";
    const char *immediates = "iInJKLMNsg";
    if (x64) {
        registers = "rqRQg";
        memory = "mogV";
        vectors = "xv";
        immediates = "inIJKLMNOeZsg";
    }
    bool with_alternatives = false;
    /* the fixed registers first: no other operand takes theirs */
    for (uint32_t i = 0; i < assembled.operands_count(); i++) {
        const SemanticNode &o = node(items[i]);
        if (!asm_string(o.at, text.data(), text.size()))
            return refuse("an asm constraint of this form");
        const char *c = text.data();
        AsmOperand made;
        made.output = o.as<SemanticNode::Kind::GnuAsmOperand>().output() != 0;
        bool early = false;
        if (made.output) {
            made.in_out = *c == '+';
            c++;
        }
        bool in_register = false, in_memory = false, in_vector = false;
        bool immediate = false;
        bool alternatives = false;
        int fixed = -1;
        for (; *c; c++) {
            if (*c == '&') {
                early = true;
            } else if (*c == '%' || *c == ',') {
                /* [ext:gnu_asm_statements] '%': commutative; ',' separates alternatives
                   ("r,m"): the operand may take any of them, as the union
                   of their classes ("rm") where no other operand's
                   alternative depends on its choice */
                if (*c == ',')
                    alternatives = true;
                continue;
            } else if (*c >= '0' && *c <= '9' && !made.output) {
                made.tied = made.tied * (made.tied > 0) * 10 + (*c - '0');
            } else if (!x64 && c[0] == 'U' && c[1] == 'm' && c[2]) {
                in_memory = true;
                c += 2;
            } else if (x64 && strchr("abcdSD", *c)) {
                static constexpr std::array<uint8_t, 6> numbers = {0, 3, 1,
                                                                   2, 6, 7};
                fixed = numbers[static_cast<size_t>(strchr("abcdSD", *c) -
                                                    "abcdSD")];
                in_register = true;
            } else if (!x64 && *c == 'Z') {
                immediate = true;
            } else if (strchr(registers, *c) || strchr(memory, *c) ||
                       strchr(vectors, *c) || strchr(immediates, *c)) {
                in_register = in_register || strchr(registers, *c);
                in_memory = in_memory || strchr(memory, *c);
                immediate = immediate || strchr(immediates, *c);
                if (strchr(vectors, *c)) {
                    in_vector = true;
                    made.low = !x64 && *c != 'w';
                }
            } else {
                return refuse("an asm constraint of this form");
            }
        }
        /* alternatives are chosen together across the operands (GCC picks
           one column of all the constraints): a union of classes per operand
           can pair "r" with "m" where no column does, so only one operand
           may have alternatives and none may be tied */
        if (alternatives) {
            if (made.tied >= 0 || with_alternatives)
                return refuse("asm alternatives that depend on each other");
            with_alternatives = true;
        }
        int64_t held = 0;
        if (made.tied >= 0) {
            if (static_cast<uint32_t>(made.tied) >= operands.size() ||
                !operands[static_cast<uint32_t>(made.tied)].output ||
                operands[static_cast<uint32_t>(made.tied)].in_out)
                return refuse("a matching asm constraint of this form");
            made.kind = operands[static_cast<uint32_t>(made.tied)].kind;
            if (made.kind != AsmKind::Register &&
                made.kind != AsmKind::VectorRegister)
                return refuse("a matching asm constraint of this form");
        } else if (in_vector && !in_register) {
            made.kind = AsmKind::VectorRegister;
        } else if (!made.output && immediate &&
                   asm_constant(
                       o.as<SemanticNode::Kind::GnuAsmOperand>().expression(),
                       held)) {
            const char *letters = text.data();
            while (*letters && !::codegen::gen::asm_immediate_letter(
                                   r.target, *letters, held))
                letters++;
            if (!x64 && !held && strchr(text.data(), 'Z'))
                made.kind = AsmKind::Zero;
            else if (*letters)
                made.kind = AsmKind::Immediate;
            else if (!in_register)
                return refuse("an asm immediate out of its constraint's "
                              "range");
        } else if (in_memory && !in_register) {
            made.kind = AsmKind::Memory;
        } else if (!in_register) {
            return refuse("an asm immediate that is not an integer constant");
        }
        /* (the trampoline's stores name general registers on x86-64) */
        if (x64 && label_count && made.output &&
            made.kind == AsmKind::VectorRegister)
            return refuse("a vector output of asm goto");
        /* [ext:gnu_asm_labels] an operand that is a local register
           variable is in its register (GCC manual 6.48.5.2) */
        if (made.kind == AsmKind::Register) {
            SemanticIndex v =
                o.as<SemanticNode::Kind::GnuAsmOperand>().expression();
            if (node(v).kind == SemanticNode::Kind::Conversion &&
                node(v).conversion() == ConversionKind::LvalueToRvalue)
                v = node(v).as<SemanticNode::Kind::Conversion>().operand();
            if (node(v).kind == SemanticNode::Kind::Entity &&
                a.entity_table[node(v).entity_a()].automatic &&
                a.entity_table[node(v).entity_a()].details().asm_label) {
                OwnedBuffer spelled;
                a.token_spelling(
                    a.entity_table[node(v).entity_a()].details().asm_label,
                    spelled.get());
                int number = gnu_register_variable_number(
                    x64, spelled.data() + 1, spelled.size() - 2);
                if (number < 0)
                    return refuse("a register variable not in a general "
                                  "register");
                if (fixed >= 0 && fixed != number)
                    return refuse("a register variable under a constraint "
                                  "of another register");
                fixed = number;
            }
        }
        if (fixed >= 0 && made.kind == AsmKind::Register) {
            made.reg = static_cast<uint32_t>(fixed);
            uint32_t bit = 1U << made.reg;
            bool is_read = !made.output || made.in_out || early;
            if ((clobbered & bit) || (made.output && (written & bit)) ||
                (is_read && (read & bit)))
                return refuse("two asm operands in one register");
            if (made.output)
                written |= bit;
            if (is_read)
                read |= bit;
            used |= bit;
        }
        operands.append(made);
    }
    auto take = [&]() -> uint32_t {
        if (x64) {
            for (uint8_t reg : x64_order)
                if (!(used & (1U << reg))) {
                    used |= 1U << reg;
                    return reg;
                }
        } else {
            for (uint32_t reg = 0; reg < 29; reg++)
                if ((reg < 16 || reg > 18) && !(used & (1U << reg))) {
                    used |= 1U << reg;
                    return reg;
                }
        }
        return no_register;
    };
    auto take_vector = [&](bool low) -> uint32_t {
        for (uint32_t i = 0; i < 32; i++) {
            uint32_t reg = i;
            if (!x64 && i >= vector_order.size())
                break;
            if (!x64)
                reg = vector_order[i];
            if (x64 && i >= 14)
                break;
            if ((!low || reg < 8) && !(used_vector & (1U << reg))) {
                used_vector |= 1U << reg;
                return reg;
            }
        }
        return no_register;
    };
    FullExpression whole(*this);
    for (uint32_t i = 0; i < assembled.operands_count(); i++) {
        const SemanticNode &o = node(items[i]);
        AsmOperand &made = operands[i];
        if (made.kind == AsmKind::Immediate || made.kind == AsmKind::Zero) {
            int64_t held = 0;
            asm_constant(o.as<SemanticNode::Kind::GnuAsmOperand>().expression(),
                         held);
            made.value = word(static_cast<uint64_t>(held));
            continue;
        }
        if (made.kind == AsmKind::Memory) {
            Address x;
            if (node(o.as<SemanticNode::Kind::GnuAsmOperand>().expression())
                        .category == ValueCategory::Prvalue ||
                !address_of(
                    o.as<SemanticNode::Kind::GnuAsmOperand>().expression(), x))
                return refuse("an asm memory operand that is not an lvalue");
            made.value = x.at;
        } else {
            if (!asm_register_operand(
                    o.as<SemanticNode::Kind::GnuAsmOperand>().expression(),
                    made))
                return false;
            if (made.tied >= 0) {
                const AsmOperand &out =
                    operands[static_cast<uint32_t>(made.tied)];
                if (out.type != made.type) {
                    /* (a narrower integer input is extended to its
                       output's width, as clang does: with zeros) */
                    if (made.in_out || !made.value ||
                        ::codegen::gen::scalar_is_float(made.scalar) ||
                        ::codegen::gen::scalar_is_float(out.scalar) ||
                        ::codegen::gen::scalar_size(made.scalar) >
                            ::codegen::gen::scalar_size(out.scalar))
                        return refuse("a matching asm operand of another type");
                    /* (zero-extended, a signed input's too) */
                    ::codegen::gen::Scalar from = made.scalar;
                    if (::codegen::gen::scalar_is_signed(from))
                        from = static_cast<::codegen::gen::Scalar>(
                            static_cast<uint8_t>(from) + 1);
                    /* (the bits above a char's or short's width cleared
                       first) */
                    made.value = b->convert(made.value, made.scalar, from);
                    made.value = b->convert(made.value, from, out.scalar);
                    made.scalar = out.scalar;
                    made.type = out.type;
                }
                continue;
            }
        }
        if (made.kind == AsmKind::VectorRegister) {
            uint32_t reg = take_vector(made.low);
            if (reg == no_register)
                return refuse("more asm operands than registers");
            made.reg = 1U << 6 | reg; /* (VIR_REGISTER_MAKE: a vector) */
            continue;
        }
        if (made.reg != no_register) {
            made.bits = ::codegen::gen::asm_stand_in_bits(r.target, made.reg);
            if (!made.bits)
                continue;
            clobbered |= 1U << made.reg;
        }
        made.reg = take();
        if (made.reg == no_register)
            return refuse("more asm operands than registers");
    }
    for (AsmOperand &o : operands)
        if (o.tied >= 0) {
            o.reg = operands[static_cast<uint32_t>(o.tied)].reg;
            o.bits = operands[static_cast<uint32_t>(o.tied)].bits;
            o.in_out = true;
        }
    auto result = [](const AsmOperand &o) {
        return o.output && (o.kind == AsmKind::Register ||
                            o.kind == AsmKind::VectorRegister);
    };
    /* asm goto: a register output goes through a slot, its register an
       in-out operand and the slot's address another, which the lowering
       stores it to on every way out */
    if (label_count)
        for (AsmOperand &o : operands) {
            if (!result(o))
                continue;
            o.slot = b->slot(16, 16);
            o.slot_reg = take();
            if (o.slot_reg == no_register)
                return refuse("more asm operands than registers");
            if (o.in_out)
                continue;
            /* an input in the same register, tied to the output or put there by a
               letter or a register variable: what the register holds on entry */
            bool from_input = false;
            for (const AsmOperand &other : operands)
                if (!other.output && other.reg == o.reg &&
                    (other.kind == AsmKind::Register ||
                     other.kind == AsmKind::VectorRegister)) {
                    o.value = other.value;
                    from_input = true;
                }
            if (from_input)
                continue;
            if (o.whole)
                o.value = b->load_vector(o.slot, o.type, 16);
            else
                o.value = b->load(
                    {.address = o.slot, .scalar = o.scalar, .align = 16});
        }
    auto descriptor = [](uint32_t i, uint32_t reg, AsmKind kind) {
        return i | reg << 8 | static_cast<uint32_t>(kind) << 16;
    };
    OwnedArray<uint32_t> words;
    words.append(0);
    words.append(0);
    uint32_t results = 0, inputs = 0;
    vir::Type type = vir::Type::Void;
    for (uint32_t i = 0; i < assembled.operands_count(); i++) {
        const AsmOperand &o = operands[i];
        if (!result(o))
            continue;
        if (o.kind == AsmKind::VectorRegister)
            clobbered_vector |= 1U << VIR_REGISTER_NUMBER(o.reg);
        else
            clobbered |= 1U << o.reg;
        if (label_count)
            continue;
        words.append(descriptor(i, o.reg, o.kind) | o.bits);
        results++;
        type = o.type;
    }
    for (uint32_t i = 0; i < assembled.operands_count(); i++) {
        const AsmOperand &o = operands[i];
        if (result(o) && !o.in_out && !label_count)
            continue;
        uint32_t d = descriptor(i, o.reg, o.kind) | o.bits;
        if (result(o))
            d |= asm_in_out;
        words.append(d);
        words.append(o.value.id);
        inputs++;
        if (result(o) && label_count) {
            words.append(descriptor(i, o.slot_reg, AsmKind::OutputSlot));
            words.append(o.slot.id);
            inputs++;
        }
    }
    if (inputs > VIR_REGISTER_CONSTRAINT_MAX)
        return refuse("more asm inputs than the allocator takes");
    words[0] = results;
    words[1] = inputs;
    /* (arm64's x19-x28 in an operand: the prologue saves them) */
    if (!x64)
        clobbered |= used & 0x1ff80000U;
    words.append(clobbered);
    words.append(clobbered_vector);
    if (results > 1)
        type = vir::Type::Multi;
    auto word_count = words.size();
    auto write = [&](const AsmOperand &o, Value v) {
        if (o.whole)
            b->store_vector(o.place.address, v, o.place.align);
        else
            b->store(o.place, v);
    };
    if (label_count) {
        OwnedArray<Label> targets;
        for (uint32_t i = 0; i <= label_count; i++)
            targets.append(b->label());
        b->inline_assembly_goto(statement, words.data(), word_count,
                                targets.data(), label_count + 1);
        auto outputs_written = [&]() {
            for (const AsmOperand &o : operands) {
                if (!result(o))
                    continue;
                if (o.whole)
                    write(o, b->load_vector(o.slot, o.type, 16));
                else
                    write(o, b->load({.address = o.slot,
                                      .scalar = o.scalar,
                                      .align = 16}));
            }
        };
        CheckedSpan<const uint32_t> labels =
            a.semantics.items(assembled.labels_first());
        for (uint32_t i = 0; i < label_count; i++) {
            b->place(targets[i + 1]);
            outputs_written();
            b->branch(named_label(labels[i]).label);
        }
        b->place(targets[0]);
        outputs_written();
        return whole.end();
    }
    Value made = b->inline_assembly(statement, words.data(), word_count, type);
    OwnedArray<Value> outputs;
    uint32_t k = 0;
    for (const AsmOperand &o : operands)
        if (result(o)) {
            Value v = made;
            if (results > 1)
                v = b->asm_result(made, o.type, k);
            outputs.append(v);
            k++;
        }
    k = 0;
    for (const AsmOperand &o : operands)
        if (result(o))
            write(o, outputs[k++]);
    return whole.end();
}

/* what a function with an asm goto must not have */
bool Emitter::jump_allowed()
{
    /* ([stmt.dcl]/2: a jump out of an object's scope destroys it: not
       built yet) */
    for (const Cleanup &c : cleanups)
        if (!c.eh_only)
            return refuse("a label or goto with objects to destroy");
    return true;
}

/* ---- statements ---- */

/* [stmt.dcl]/2: a jump destroys what is live where it is made and not at
   its label, which is what was made after the label's last (no jump may
   enter an object's scope) */
bool Emitter::goto_statement(const SemanticNode &n)
{
    auto goto_statement_node = n.as<SemanticNode::Kind::GotoStatement>();
    NamedLabel &target =
        named_label(static_cast<uint32_t>(goto_statement_node.identifier()));
    if (b->is_terminated())
        return true;
    if (target.placed) {
        if (!leave(target.depth, false))
            return false;
        if (named_destroyed && !target.named &&
            !destroy(named_object.at, named_destructor, {}))
            return false;
        b->branch(target.label);
        return true;
    }
    if (!named_destroyed &&
        std::all_of(cleanups.begin(), cleanups.end(),
                    [](const Cleanup &c) { return c.eh_only; })) {
        b->branch(target.label);
        return true;
    }
    ForwardGoto g = {.identifier = target.identifier,
                     .from = b->label(),
                     .first = goto_cleanups.size(),
                     .count = cleanups.size(),
                     .named = named_destroyed,
                     .tries = tries.size()};
    for (const Cleanup &c : cleanups)
        goto_cleanups.append(c);
    forward_gotos.append(g);
    b->branch(g.from);
    return true;
}

bool Emitter::identifier_label(const SemanticNode &n)
{
    auto identifier_label_node = n.as<SemanticNode::Kind::IdentifierLabel>();
    NamedLabel &l =
        named_label(static_cast<uint32_t>(identifier_label_node.identifier()));
    l.placed = true;
    l.named = named_destroyed;
    l.depth = cleanups.size();
    for (size_t k = goto_scope; k < forward_gotos.size(); k++) {
        const ForwardGoto g = forward_gotos[k];
        if (g.identifier != l.identifier)
            continue;
        if (!b->is_terminated())
            b->branch(l.label);
        b->place(g.from);
        /* what was live at the goto, so that one that throws unwinds what
           is below it, as at any other exit */
        OwnedArray<Cleanup> here;
        for (const Cleanup &c : cleanups)
            here.append(c);
        cleanups.resize(0);
        for (uint32_t i = 0; i < g.count; i++)
            cleanups.append(goto_cleanups[g.first + i]);
        /* (a try block left by the jump would not catch it) */
        for (uint32_t i = l.depth; r.exceptions && i < g.count; i++)
            if (g.tries > tries.size() && may_throw(cleanups[i]))
                return refuse("a destructor that may throw");
        bool left = leave(l.depth, false);
        cleanups.resize(0);
        for (const Cleanup &c : here)
            cleanups.append(c);
        if (!left)
            return false;
        if (g.named && !l.named &&
            !destroy(named_object.at, named_destructor, {}))
            return false;
        b->branch(l.label);
    }
    b->place(l.label);
    /* (an inlined body's label has no address) */
    uint32_t reference = 0;
    if (inlined.empty())
        reference = r.unit.label_reference(l.identifier);
    if (reference) {
        b->named_label(l.label, reference);
        l.referenced = true;
    }
    return statement(identifier_label_node.substatement());
}

bool Emitter::statement(SemanticIndex index)
{
    if (!index)
        return true;
    /* (a copy: lowering a child can fold a constant expression, which adds
       semantic nodes and moves the table) */
    const SemanticNode n = node(index);
    /* -g: a statement's code is at its line ([impl.clang]: a block has
       none of its own) */
    if (r.has_locations && !nodebug_inline &&
        n.kind != SemanticNode::Kind::Block &&
        n.kind != SemanticNode::Kind::Declarations) {
        location = r.unit.location_of(n.at);
        b->location(location);
        debug_event(::codegen::gen::DebugEvent::Position, location);
    }
    bool scoped = n.kind == SemanticNode::Kind::Block && index != debug_body;
    if (scoped)
        debug_event(::codegen::gen::DebugEvent::Enter, 0);
    switch (n.kind) {
    case SemanticNode::Kind::Block:
    case SemanticNode::Kind::Declarations: {
        auto mark = cleanups.size();
        uint64_t bytes = block_bytes;
        if (n.kind == SemanticNode::Kind::Block)
            block_depth++;
        uint32_t first = 0, count = 0;
        if (n.kind == SemanticNode::Kind::Block) {
            auto held = n.as<SemanticNode::Kind::Block>();
            first = held.statements_first();
            count = held.statements_count();
        } else {
            auto list = n.as<SemanticNode::Kind::Declarations>();
            first = list.declarations_first();
            count = list.declarations_count();
        }
        NodeList items = a.semantics.nodes(first);
        for (uint32_t i = 0; i < count; i++)
            if (!statement(items[i]))
                return false;
        /* (a declarations node's variables are the enclosing block's) */
        if (n.kind == SemanticNode::Kind::Declarations)
            return true;
        if (scoped)
            debug_event(::codegen::gen::DebugEvent::Leave, 0);
        /* the block's storage is free once its cleanups have run */
        bool left = leave(mark, true);
        block_depth--;
        block_bytes = bytes;
        return left;
    }
    case SemanticNode::Kind::NullStatement:
        return true;
    case SemanticNode::Kind::ExpressionStatement: {
        auto evaluated = n.as<SemanticNode::Kind::ExpressionStatement>();
        /* (c: a discarded prvalue is materialized, [expr.context]/2,
           which a scalar's needs nothing for; d: a constructor's
           statement for one object kind) */
        if (evaluated.variant() && !r.variant)
            return refuse("a statement of a constructor variant");
        /* [class.base.init]/13: a virtual base is the complete object
           variants' to construct and destroy */
        if (of_other_variant(n))
            return true;
        FullExpression whole(*this);
        return discard(evaluated.expression()) && whole.end();
    }
    case SemanticNode::Kind::ArrayLoop: {
        auto loop = n.as<SemanticNode::Kind::ArrayLoop>();
        SemanticIndex substatement = loop.substatement();
        Value slot = b->slot(8, 8);
        Place counter = {.address = slot, .scalar = Scalar::I64, .align = 8};
        auto count = static_cast<int64_t>(loop.elements());
        int64_t first = 0, step = 1, end = count;
        if (loop.backwards()) {
            first = count - 1;
            step = -1;
            end = -1;
        }
        b->store(counter, b->integer(vir::Type::I64, first));
        /* [except.ctor]/3: the elements built are destroyed if a later one
           throws */
        SemanticIndex built = substatement;
        for (uint32_t depth = 0;
             built && node(built).kind != SemanticNode::Kind::Construct;
             depth++) {
            if (depth == 4)
                built = {};
            else
                built = node(built).children()[0];
        }
        QualifiedType destructible;
        /* (no construction found: guarded) */
        bool trivial =
            built && !a.element_destructor(node(built).type, destructible);
        /* (an assignment's or a destruction's loop constructs nothing) */
        const SemanticNode &each = node(substatement);
        if (each.kind == SemanticNode::Kind::ExpressionStatement &&
            each.as<SemanticNode::Kind::ExpressionStatement>().expression()) {
            const SemanticNode &x =
                node(each.as<SemanticNode::Kind::ExpressionStatement>()
                         .expression());
            if (x.kind != SemanticNode::Kind::Construct &&
                !(x.kind == SemanticNode::Kind::Assignment &&
                  x.as<SemanticNode::Kind::Assignment>().member_store()))
                trivial = true;
        }
        Cleanup whole;
        if (!trivial && built && !loop.backwards() &&
            node(substatement).children()[0] == built &&
            node(built).as<SemanticNode::Kind::Construct>().object() &&
            record(node(built).type).kind == Type::Kind::ClassType &&
            node(node(built).as<SemanticNode::Kind::Construct>().object())
                    .kind == SemanticNode::Kind::Subscript) {
            /* element 0's address is the array's */
            Value current = array_index;
            array_index = b->integer(vir::Type::I64, 0);
            Address first_element;
            if (!address_of(
                    node(built).as<SemanticNode::Kind::Construct>().object(),
                    first_element))
                return false;
            array_index = current;
            cleanup_of(node(built).type, first_element.at, whole);
            whole.step = a.size_of_type(node(built).type);
            whole.eh_only = true;
        }
        Label head = b->label(), body = b->label(), done = b->label();
        b->place(head);
        b->branch_if(b->compare(Compare::Ne, b->load(counter),
                                b->integer(vir::Type::I64, end), true),
                     body, done);
        b->place(body);
        Value outer = array_index;
        array_index = b->load(counter);
        auto mark = cleanups.size();
        if (whole.step) {
            Cleanup so_far = whole;
            so_far.built = counter.address;
            cleanups.append(so_far);
        }
        uint32_t spare = 0;
        uint32_t *counted = &partial;
        if (trivial || whole.step)
            counted = &spare;
        Counted guarded(*counted);
        Counted repeated(branches);
        bool ok = statement(substatement);
        forget(mark, [](const Cleanup &c) { return c.eh_only; });
        array_index = outer;
        if (!ok)
            return false;
        b->store(counter,
                 b->binary(::codegen::gen::Binary::Add, b->load(counter),
                           b->integer(vir::Type::I64, step), false, false));
        b->branch(head);
        b->place(done);
        if (whole.step && initializing_members) {
            whole.count = static_cast<uint64_t>(count);
            cleanups.append(whole);
        }
        return true;
    }
    case SemanticNode::Kind::DeclarationStatement:
        return declaration(n);
    case SemanticNode::Kind::GnuAsmStatement:
        /* (by the table's own entry: the unit finds its asm record by the
           node's address, which a copy does not have) */
        return asm_statement(node(index));
    case SemanticNode::Kind::IdentifierLabel:
        return identifier_label(n);
    case SemanticNode::Kind::GotoStatement:
        return goto_statement(n);
    case SemanticNode::Kind::AssumeStatement:
        /* [dcl.attr.assume]: not evaluated, and may be ignored */
        return true;
    case SemanticNode::Kind::IfStatement:
    case SemanticNode::Kind::SwitchStatement: {
        /* [stmt.if]/3, [stmt.switch]/7: an init-statement before the
           statement, in a block around both */
        /* (-g: the C lowering's block around them) */
        SemanticIndex init = {}, cond = {};
        if (n.kind == SemanticNode::Kind::IfStatement) {
            auto chosen = n.as<SemanticNode::Kind::IfStatement>();
            init = chosen.init();
            cond = chosen.condition();
        } else {
            auto chosen = n.as<SemanticNode::Kind::SwitchStatement>();
            init = chosen.init();
            cond = chosen.condition();
        }
        bool wrapped =
            init || (cond && node(cond).kind ==
                                 SemanticNode::Kind::ConditionDeclaration);
        if (wrapped)
            debug_event(::codegen::gen::DebugEvent::Enter, 0);
        bool done = false;
        if (!init) {
            done = selection(n);
        } else {
            auto mark = cleanups.size();
            done = statement(init) && selection(n) && leave(mark, true);
        }
        if (wrapped)
            debug_event(::codegen::gen::DebugEvent::Leave, 0);
        return done;
    }
    case SemanticNode::Kind::WhileStatement:
    case SemanticNode::Kind::ForStatement: {
        bool is_for = n.kind == SemanticNode::Kind::ForStatement;
        auto outer = cleanups.size();
        SemanticIndex cond = {}, step = {}, body = {}, init = {};
        if (!is_for) {
            auto loop = n.as<SemanticNode::Kind::WhileStatement>();
            cond = loop.condition();
            body = loop.substatement();
        } else {
            auto loop = n.as<SemanticNode::Kind::ForStatement>();
            init = loop.init();
            /* (-g: the C lowering's block around the init-statement and the
               loop) */
            if (init && node(init).kind != SemanticNode::Kind::NullStatement)
                debug_event(::codegen::gen::DebugEvent::Enter, 0);
            if (!statement(init))
                return false;
            cond = loop.condition();
            step = loop.step();
            body = loop.substatement();
        }
        Label head = b->label(), enter = b->label(), next = b->label(),
              exit = b->label(), ended = b->label();
        /* [stmt.while]/2: a variable the condition declares is made and
           destroyed each iteration (a for's after its expression,
           [stmt.for]/1), and when the condition is false */
        auto declared = cleanups.size();
        b->place(head);
        if (cond) {
            if (!condition(cond, enter, ended))
                return false;
        }
        auto held = cleanups.size();
        if (cond) {
            b->place(ended);
            if (!leave(declared, false))
                return false;
            b->branch(exit);
        }
        b->place(enter);
        loops.append({.exit = exit,
                      .next = next,
                      .cleanups = declared,
                      .next_cleanups = held});
        if (!statement(body))
            return false;
        loops.resize(loops.size() - 1);
        b->place(next);
        if (step) {
            FullExpression whole(*this);
            if (!discard(step) || !whole.end())
                return false;
        }
        if (!leave(declared, true))
            return false;
        b->branch(head);
        b->place(exit);
        if (init && node(init).kind != SemanticNode::Kind::NullStatement)
            debug_event(::codegen::gen::DebugEvent::Leave, 0);
        return leave(outer, true);
    }
    case SemanticNode::Kind::DoStatement: {
        Label top = b->label(), next = b->label(), exit = b->label();
        b->place(top);
        auto inside = cleanups.size();
        loops.append({.exit = exit,
                      .next = next,
                      .cleanups = inside,
                      .next_cleanups = inside});
        auto loop = n.as<SemanticNode::Kind::DoStatement>();
        if (!statement(loop.substatement()))
            return false;
        loops.resize(loops.size() - 1);
        b->place(next);
        if (!condition(loop.condition(), top, exit))
            return false;
        b->place(exit);
        return true;
    }
    case SemanticNode::Kind::BreakStatement:
    case SemanticNode::Kind::ContinueStatement: {
        size_t i = loops.size();
        while (i > 0 && n.kind == SemanticNode::Kind::ContinueStatement &&
               loops[i - 1].is_switch)
            i--;
        if (!i)
            return refuse("a break or continue outside a loop");
        const Loop &l = loops[i - 1];
        uint32_t mark = l.cleanups;
        if (n.kind == SemanticNode::Kind::ContinueStatement)
            mark = l.next_cleanups;
        if (!leave(mark, false))
            return false;
        if (n.kind == SemanticNode::Kind::BreakStatement)
            b->branch(l.exit);
        else
            b->branch(l.next);
        return true;
    }
    case SemanticNode::Kind::IndirectGotoStatement: {
        /* [ext:gnu_labels_as_values]: no destructor runs (the analysis
           checked that no target leaves an object's scope) */
        if (!inlined.empty())
            return refuse("a label in an always_inline function");
        FullExpression whole(*this);
        Value target =
            value(n.as<SemanticNode::Kind::IndirectGotoStatement>().address());
        if (!target || !whole.end())
            return false;
        if (!b->is_terminated())
            b->indirect_branch(target);
        return true;
    }
    case SemanticNode::Kind::TryStatement:
        begin_try(n);
        return statement(n.as<SemanticNode::Kind::TryStatement>().block()) &&
               end_try(n, false);
    case SemanticNode::Kind::CaseLabel:
    case SemanticNode::Kind::DefaultLabel: {
        size_t i = case_targets.size();
        while (i > 0 && case_targets[i - 1].node != index)
            i--;
        if (!i)
            return refuse("a case label outside its switch");
        b->place(case_targets[i - 1].label);
        return statement(n.children()[0]);
    }
    case SemanticNode::Kind::ReturnStatement: {
        /* the operand's temporaries, destroyed with the locals */
        FullExpression returned_operand(*this);
        if (!inlined.empty())
            return inline_return(n);
        auto returned = n.as<SemanticNode::Kind::ReturnStatement>();
        SemanticIndex operand = returned.operand();
        /* (a musttail call not made by call_symbol is refused at the end of
           the function) */
        if (returned.musttail()) {
            SemanticIndex call = operand;
            /* (a reference result: the lvalue the call gives, bound) */
            if (call && node(call).kind == SemanticNode::Kind::BindReference &&
                node(node(call)
                         .as<SemanticNode::Kind::BindReference>()
                         .operand())
                        .category != ValueCategory::Prvalue)
                call = node(call)
                           .as<SemanticNode::Kind::BindReference>()
                           .operand();
            if (!call || node(call).kind != SemanticNode::Kind::Call)
                return refuse("a musttail return of this form");
            tail_node = node(call);
            tail_wanted++;
        }
        if (!has_result) {
            if (operand && !discard(operand))
                return false;
            return return_void();
        }
        if (!operand)
            return refuse("a return without a value");
        if (result_argument.aggregate && named_return &&
            a.index_of(a.returned_variable(operand)) == named_return)
            return return_named();
        if (result_argument.aggregate)
            return return_object(operand);
        QualifiedType to;
        Value v;
        if (referee_of(record(a.entity_table[r.function].type).operand, to))
            v = reference(operand);
        else
            v = value(operand);
        if (!v)
            return false;
        /* [stmt.return]/3: the value, then the destruction of the
           locals */
        if (!leave(0, false))
            return false;
        b->return_value(b->to_piece(v, result_scalar));
        return true;
    }
    default:
        return refuse(semantic_kind_name(n.kind));
    }
}

/* [ext:clang_vla] an array whose bound is evaluated here, on the stack
   until its scope is left */
bool Emitter::variable_array(EntityIndex e, QualifiedType t)
{
    if (!inlined.empty())
        return refuse("an asm or variable length array in an always_inline "
                      "function");
    const Type &k = record(t);
    QualifiedType destructible;
    if ((!a.has_variable_bound(k.operand) && !a.size_of_type(k.operand)) ||
        a.element_destructor(k.operand, destructible))
        return refuse("a variable length array of these elements");
    if (!evaluate_bounds(t))
        return false;
    Value bytes = bytes_of(t);
    uint32_t align =
        std::max(align_of(k.operand), a.entity_table[e].details().alignment);
    cleanups.append(
        {.object = b->stack_save(), .destructor = {}, .stack = true});
    Value room = bytes;
    if (align > 16)
        room = op(Binary::Add, bytes, word(align));
    Value at = b->stack_allocate(room);
    if (align > 16) {
        Value address = b->convert(at, Scalar::Ptr, Scalar::U64);
        at = b->offset(at, op(Binary::And, op(Binary::Sub, word(0), address),
                              word(align - 1)));
    }
    if (auto_zeroed(a.entity_table[e])) {
        Signature three;
        three.parameter(Scalar::Ptr);
        three.parameter(Scalar::I32);
        three.parameter(Scalar::U64);
        std::array<Value, 3> arguments = {
            at, b->to_piece(b->integer(vir::Type::I32, 0), Scalar::I32), bytes};
        b->call(b->symbol_address(r.unit.memset_symbol().index), three,
                arguments.data(), 3, Scalar::Ptr, false);
    }
    Local l;
    l.entity = e;
    l.object = true;
    l.referee = t;
    l.place = {.address = at, .scalar = Scalar::I8, .align = align};
    locals.append(l);
    describe_indirect(e, at);
    return true;
}

/* the bytes of an object of type t: of a variable length array type, as
   its bounds made them where they were evaluated; no value: not met */
Value Emitter::bytes_of(QualifiedType t)
{
    if (!a.has_variable_bound(t) || record(t).kind != Type::Kind::Array)
        return word(a.size_of_type(t));
    for (size_t i = variable_arrays.size(); i-- > 0;)
        if (variable_arrays[i].type == t.unqualified())
            return b->load({.address = variable_arrays[i].bytes,
                            .scalar = Scalar::U64,
                            .align = 8});
    return {};
}

/* [ext:clang_vla] the bounds of the variably modified type t, evaluated
   here, outermost first, and the bytes of each array type in it kept; one
   met before (named again through a typedef) keeps its own */
bool Emitter::evaluate_bounds(QualifiedType t)
{
    const Type &k = record(t);
    switch (k.kind) {
    case Type::Kind::Pointer:
    case Type::Kind::LvalueReference:
    case Type::Kind::RvalueReference:
    case Type::Kind::PointerToMember:
        return evaluate_bounds(k.operand);
    case Type::Kind::Array:
        break;
    default:
        return true;
    }
    if (!a.has_variable_bound(t) || bytes_of(t))
        return true;
    Value count = word(k.bound);
    if (k.variable_bound) {
        Scalar s = Scalar::I64;
        if (!scalar_of(node(k.variable_bound).type, s))
            return refuse("a variable length array's bound");
        /* (a cleanup of the stack around it is not the bound's) */
        FullExpression bound(*this);
        Value v = value(k.variable_bound);
        if (!v)
            return false;
        count = b->convert(v, s, Scalar::U64);
        if (!bound.end())
            return false;
    }
    /* (kept: the element's bounds may branch) */
    Value counted = b->slot(8, 8);
    Place kept_count = {.address = counted, .scalar = Scalar::U64, .align = 8};
    b->store(kept_count, count);
    if (!evaluate_bounds(k.operand))
        return false;
    Value element = bytes_of(k.operand);
    if (!element)
        return refuse("a variably modified type of these elements");
    Value kept = b->slot(8, 8);
    b->store({.address = kept, .scalar = Scalar::U64, .align = 8},
             op(Binary::Mul, b->load(kept_count), element));
    variable_arrays.append({.type = t.unqualified(), .bytes = kept});
    return true;
}

Value Emitter::variable_size(const SemanticNode &n)
{
    auto variable_size_node = n.as<SemanticNode::Kind::VariableSize>();
    /* (sizeof a type-id that writes the bounds evaluates them) */
    if (!evaluate_bounds(variable_size_node.array()))
        return {};
    Value bytes = bytes_of(variable_size_node.array());
    if (!bytes)
        return refused("the size of a variably modified type not declared "
                       "here");
    return bytes;
}

void Emitter::extend_members(SemanticIndex list)
{
    const SemanticNode &x = node(list);
    /* (op 1: from parentheses, which extend nothing) */
    if (x.kind != SemanticNode::Kind::InitializerList || x.op)
        return;
    NodeList items = a.semantics.nodes(
        x.as<SemanticNode::Kind::InitializerList>().elements_first());
    for (uint32_t i = 0;
         i < x.as<SemanticNode::Kind::InitializerList>().elements_count();
         i++) {
        if (node(items[i]).kind != SemanticNode::Kind::BindReference) {
            extend_members(items[i]);
            continue;
        }
        SemanticIndex target =
            node(items[i]).as<SemanticNode::Kind::BindReference>().operand();
        SemanticIndex whole = bound_temporary(target);
        if (node(whole).category == ValueCategory::Prvalue)
            target = whole;
        extended_members.append(target);
    }
}

bool Emitter::take_extended(SemanticIndex index)
{
    if (index == extending) {
        extending = {};
        return true;
    }
    for (SemanticIndex i : extended_members)
        if (i == index)
            return true;
    return false;
}

/* a slot for e, a scalar or a reference, in scope from now */
void Emitter::debug_event(uint32_t kind, uint32_t payload)
{
    /* (an inlined body's are not the function's) */
    if (r.has_locations && !nodebug_inline && inlined.empty())
        r.named_blocks.debug_events.push(kind << 28 | payload);
}

void Emitter::describe(const Local &l)
{
    /* (an inlined body's are not the function's) */
    if (!l.entity || !inlined.empty())
        return;
    uint32_t symbol = 0;
    if (r.has_variables)
        symbol = r.unit.variable_of(l.entity);
    if (symbol)
        debug_event(::codegen::gen::DebugEvent::Local, symbol);
    b->describe(l.place.address, symbol, r.keep_variables);
}

void Emitter::describe_indirect(EntityIndex e, Value address)
{
    /* (above -O0 it has no location, as the walker's) */
    if (!e)
        return;
    uint32_t symbol = 0;
    if (r.has_variables)
        symbol = r.unit.variable_of(e);
    if (symbol)
        debug_event(::codegen::gen::DebugEvent::Local, symbol);
    if (!r.keep_variables)
        return;
    Place held = {.address = b->slot(8, 8), .scalar = Scalar::Ptr, .align = 8};
    b->describe(held.address, symbol, true, true);
    b->store(held, address);
}

bool Emitter::add_local(EntityIndex e, QualifiedType t, Local &l)
{
    Scalar s = Scalar::I64;
    Type::Kind k = record(t).kind;
    /* [dcl.align]: an alignment-specifier (or aligned attribute) of the
       variable's own, never below its type's */
    uint32_t requested = 0;
    if (e)
        requested = a.entity_table[e].details().alignment;
    if (in_memory(t) || k == Type::Kind::Array) {
        uint64_t size = a.size_of_type(t);
        /* [ext:gnu_zero_length_array] an object of no bytes */
        /* (also a class, complete here, of only such arrays) */
        if (!size && (k == Type::Kind::ClassType ||
                      (k == Type::Kind::Array && record(t).bound_known)))
            size = 1;
        if (!size)
            return refuse("an object of an incomplete or variable size");
        uint32_t align = align_of(t);
        common::keep_max(align, requested);
        l.entity = e;
        l.object = true;
        l.referee = t;
        stack_object = true;
        l.place = {.address = local_slot(size, align),
                   .scalar = Scalar::I8,
                   .align = align};
        locals.append(l);
        describe(l);
        return true;
    }
    if (!piece_of(t, s) && !atomic_of(t, s))
        return refuse("a variable that is not a scalar");
    uint32_t size = ::codegen::gen::scalar_size(s);
    uint32_t align = size;
    common::keep_max(align, requested);
    l.entity = e;
    l.reference = referee_of(t, l.referee);
    l.place = {.address = local_slot(size, align),
               .scalar = s,
               .align = align,
               .is_volatile = !l.reference && t.cv().has(cv_volatile)};
    locals.append(l);
    describe(l);
    return true;
}

void Emitter::register_destructor(const StaticGuard &g, uint32_t destroyer,
                                  Value object)
{
    Signature registration;
    registration.result(Scalar::I32);
    for (int i = 0; i < 3; i++)
        registration.parameter(Scalar::Ptr);
    const std::array<Value, 3> arguments = {
        b->symbol_address(destroyer), object, b->symbol_address(g.dso_handle)};
    b->call(b->symbol_address(g.atexit), registration, arguments.data(), 3,
            Scalar::I32, true);
}

/* [class.temporary]/6: the reference bindings of a static's initializer
   whose temporaries live as long as it: the initializer itself, or a
   reference member's in its braced list */
void Emitter::static_extensions(SemanticIndex index)
{
    if (!index)
        return;
    const SemanticNode &n = node(index);
    if (n.kind == SemanticNode::Kind::BindReference) {
        static_bindings.append(index);
        return;
    }
    /* (op 1: from parentheses, which extend nothing) */
    if (n.kind != SemanticNode::Kind::InitializerList)
        return;
    auto list = n.as<SemanticNode::Kind::InitializerList>();
    if (list.parenthesized())
        return;
    NodeList items = a.semantics.nodes(list.elements_first());
    for (uint32_t i = 0; i < list.elements_count(); i++)
        static_extensions(items[i]);
}

/* [dcl.init.list]/6: the compound literal that is the backing array of a
   std::initializer_list initialized by init, or 0 */
SemanticIndex Emitter::static_backing_literal(SemanticIndex init) const
{
    if (!init)
        return {};
    if (node(init).kind == SemanticNode::Kind::BindReference)
        init = node(init).as<SemanticNode::Kind::BindReference>().operand();
    const SemanticNode &list = node(init);
    if (list.kind != SemanticNode::Kind::InitializerList ||
        list.as<SemanticNode::Kind::InitializerList>().elements_count() != 2 ||
        record(list.type).kind != Type::Kind::ClassType)
        return {};
    const SemanticNode &first = node(a.semantics.nodes(
        list.as<SemanticNode::Kind::InitializerList>().elements_first())[0]);
    if (first.kind != SemanticNode::Kind::Conversion ||
        node(first.as<SemanticNode::Kind::Conversion>().operand()).kind !=
            SemanticNode::Kind::CompoundLiteral)
        return {};
    return first.as<SemanticNode::Kind::Conversion>().operand();
}

/* the next object of static storage the initialization makes, in the order
   the C lowering made their symbols */
Value Emitter::next_static_temporary(uint32_t &destroyer, SemanticIndex n,
                                     bool backing)
{
    const StaticGuard &g = *static_context;
    StaticTemporary made;
    if (r.static_temporaries) {
        if (!r.unit.static_temporary(static_variable, n, backing, static_taken,
                                     &made))
            return refused("a static's temporary without a symbol");
        static_taken++;
    } else if (static_taken >= g.temporaries.size()) {
        return refused("a static's temporary without a symbol");
    } else {
        made = g.temporaries[static_taken++];
    }
    const StaticTemporary &t = made;
    destroyer = t.destroyer;
    if (g.temporary_per_thread)
        return b->thread_address(t.symbol, g.temporary_model);
    return b->symbol_address(t.symbol);
}

/* [class.temporary]/6: the prvalue bound, made in a static temporary */
Value Emitter::static_bound(SemanticIndex bound)
{
    const StaticGuard &g = *static_context;
    const SemanticNode &o = node(bound);
    /* (its destructor comes from its type, below) */
    uint32_t made_destroyer = 0;
    Value address = next_static_temporary(made_destroyer, bound, false);
    if (!address)
        return {};
    Scalar s = Scalar::I64;
    uint32_t align = align_of(o.type);
    if (in_memory(o.type) || record(o.type).kind == Type::Kind::Array) {
        if (!initialize({.at = address, .align = align}, o.type, bound))
            return {};
    } else if (scalar_of(o.type, s)) {
        Value v = value(bound);
        if (!v)
            return {};
        b->store({.address = address, .scalar = s, .align = align}, v);
    } else {
        return refused("a guarded static reference");
    }
    QualifiedType element;
    if (EntityIndex d = a.index_of(a.element_destructor(o.type, element))) {
        SymbolIndex destroyer = r.unit.special_symbol_of(d);
        if (record(o.type).kind != Type::Kind::ClassType || !destroyer ||
            !g.atexit || !g.dso_handle)
            return refused("a static's destructor without a registration");
        register_destructor(g, destroyer.index, address);
    }
    return address;
}

/* [dcl.init.ref], [class.temporary]/6: the reference at object bound, a
   prvalue in the static temporary the symbol names */
bool Emitter::static_reference(SemanticIndex init, Value object)
{
    SemanticIndex bound = init;
    if (node(bound).kind == SemanticNode::Kind::BindReference)
        bound = node(bound).as<SemanticNode::Kind::BindReference>().operand();
    Value address;
    if (node(bound).category != ValueCategory::Prvalue) {
        /* [class.temporary]/6: a temporary extended through a member lives
           as the static does, which a frame slot would not */
        SemanticIndex root = bound;
        bool member = false;
        for (;;) {
            SemanticNode::Kind k = node(root).kind;
            if (k == SemanticNode::Kind::Member ||
                k == SemanticNode::Kind::Conversion) {
                member = member || k == SemanticNode::Kind::Member;
                if (k == SemanticNode::Kind::Member)
                    root = node(root).as<SemanticNode::Kind::Member>().object();
                else
                    root = node(root)
                               .as<SemanticNode::Kind::Conversion>()
                               .operand();
                continue;
            }
            /* a cast of the temporary to a reference: *(T *)&prvalue */
            if (k == SemanticNode::Kind::Indirection) {
                SemanticIndex p =
                    node(root).as<SemanticNode::Kind::Indirection>().operand();
                while (node(p).kind == SemanticNode::Kind::Conversion) {
                    SemanticIndex of =
                        node(p).as<SemanticNode::Kind::Conversion>().operand();
                    if (!of)
                        break;
                    p = of;
                }
                SemanticIndex taken = {};
                if (node(p).kind == SemanticNode::Kind::Address)
                    taken = node(p).as<SemanticNode::Kind::Address>().operand();
                if (taken) {
                    root = taken;
                    continue;
                }
            }
            break;
        }
        if (member && node(root).category == ValueCategory::Prvalue &&
            record(node(root).type).kind == Type::Kind::ClassType)
            return refuse(
                "a temporary extended through a member at static storage");
        address = reference(init);
    } else {
        address = static_bound(bound);
    }
    if (!address)
        return false;
    b->store({.address = object, .scalar = Scalar::Ptr, .align = 8}, address);
    return true;
}

/* the backing arrays of the std::initializer_lists init initializes, the
   lists of a list too: they live as the static does ([class.temporary]/6) */
void Emitter::collect_static_literals(SemanticIndex init)
{
    if (SemanticIndex own = static_backing_literal(init))
        static_literals.append(own);
    while (init && (node(init).kind == SemanticNode::Kind::Conversion ||
                    node(init).kind == SemanticNode::Kind::BindReference))
        init = node(init).children()[0];
    if (!init || node(init).kind != SemanticNode::Kind::InitializerList)
        return;
    auto list = node(init).as<SemanticNode::Kind::InitializerList>();
    uint32_t count = list.elements_count();
    NodeList items = a.semantics.nodes(list.elements_first());
    for (uint32_t i = 0; i < count; i++)
        collect_static_literals(items[i]);
}

/* the initialization of static variable n at object, its guard aborted by an
   exception (aborted: none if 0), and its destructor's registration */
bool Emitter::static_object(EntityIndex variable, SemanticIndex init,
                            const StaticGuard &g, Value object, Value aborted,
                            bool constant, EntityIndex destructor, Scalar s)
{
    const Entity &x = a.entity_table[variable];
    if (!constant) {
        bool aborting = aborted.id != 0;
        /* (below the initializer's temporaries, which unwind first) */
        auto mark = cleanups.size();
        if (aborting)
            cleanups.append({.object = aborted, .abort = g.abort});
        FullExpression initializer(*this);
        uint32_t align = align_of(x.type);
        common::keep_max(align, x.details().alignment);
        QualifiedType referee;
        /* (a static in this one's initializer has its own) */
        Optional<const StaticGuard &> outer_context = static_context;
        uint32_t outer_taken = static_taken;
        OwnedArray<SemanticIndex> outer_literals(std::move(static_literals));
        OwnedArray<SemanticIndex> outer_bindings(std::move(static_bindings));
        EntityIndex outer_variable = static_variable;
        static_variable = variable;
        static_context = g;
        static_taken = 0;
        static_literals.clear();
        collect_static_literals(init);
        static_bindings.clear();
        static_extensions(static_root);
        if (referee_of(x.type, referee)) {
            if (!static_reference(init, object))
                return false;
        } else if (in_memory(x.type) ||
                   record(x.type).kind == Type::Kind::Array) {
            if (!initialize({.at = object, .align = align}, x.type, init))
                return false;
        } else {
            Value v = value(init);
            if (!v)
                return false;
            b->store({.address = object,
                      .scalar = s,
                      .align = align,
                      .is_volatile = x.type.cv().has(cv_volatile)},
                     v);
        }
        uint32_t taken = static_taken;
        static_variable = outer_variable;
        static_context = outer_context;
        static_taken = outer_taken;
        static_literals = std::move(outer_literals);
        static_bindings = std::move(outer_bindings);
        if (!r.static_temporaries && taken != g.temporaries.size())
            return refuse("a static class initialized by a list");
        if (!initializer.end())
            return false;
        if (aborting) {
            if (cleanups.size() != mark + 1)
                return refuse("a static's initializer that leaves an object");
            cleanups.resize(mark);
        }
    }
    if (destructor) {
        uint32_t destroyer = g.array_destroyer;
        Value destroyed = b->integer(vir::Type::Ptr, 0);
        if (record(x.type).kind == Type::Kind::ClassType) {
            destroyer = r.unit.special_symbol_of(destructor).index;
            destroyed = object;
        }
        if (!destroyer || !g.atexit || !g.dso_handle)
            return refuse("a static's destructor without a registration");
        register_destructor(g, destroyer, destroyed);
    }
    return true;
}

/* [stmt.dcl]/3 of one thread's object: no concurrent initialization, a
   thread-local guard set once the object is made, as clang */
bool Emitter::thread_static(const SemanticNode &n, const StaticGuard &g,
                            uint32_t object_symbol, bool constant,
                            EntityIndex destructor, Scalar s)
{
    auto declared = n.as<SemanticNode::Kind::DeclarationStatement>();
    /* (the guard is this unit's own: local-exec unless the output needs
       more, as the object) */
    ThreadAccess access;
    if (!r.unit.thread_access(n.entity_a(), &access) || access.wrapper)
        return refuse("a thread-local static without a symbol");
    Place guard = {.address = b->thread_address(g.guard, access.model),
                   .scalar = Scalar::U8,
                   .align = 1};
    Label unmade = b->label(), done = b->label();
    b->branch_if(truth(b->load(guard), Scalar::U8), done, unmade);
    b->place(unmade);
    Value object = b->thread_address(object_symbol, access.model);
    if (!static_object(n.entity_a(), declared.initializer(), g, object, {},
                       constant, destructor, s))
        return false;
    b->store(guard, b->integer(vir::Type::I32, 1));
    b->branch(done);
    b->place(done);
    return true;
}

/* [stmt.dcl]/3, [abi:guards]: initialized once, the first time control
   passes: the guard's first byte read with acquire semantics, then
   __cxa_guard_acquire, the initialization, the destructor's registration
   ([basic.start.term]/3) and __cxa_guard_release; an exception leaving the
   initialization calls __cxa_guard_abort ([stmt.dcl]/3) */
bool Emitter::guarded_static(const SemanticNode &n)
{
    auto declared = n.as<SemanticNode::Kind::DeclarationStatement>();
    const Entity &x = a.entity_table[n.entity_a()];
    QualifiedType element, referee;
    EntityIndex destructor = a.index_of(a.element_destructor(x.type, element));
    bool constant =
        constants.static_initialized(n.entity_a(), declared.initializer());
    Type::Kind k = record(x.type).kind;
    Scalar s = Scalar::I64;
    bool reference = referee_of(x.type, referee);
    bool object_like = in_memory(x.type) || k == Type::Kind::Array;
    if (!constant && !reference && !object_like && !scalar_of(x.type, s))
        return refuse("a static of this type with dynamic initialization");
    StaticGuard g;
    bool per_thread = x.c11_thread_local || x.cxx_thread_local;
    if (!guard_of(n.entity_a(), &g))
        return refuse("a static local without a guard");
    SymbolIndex object_symbol = r.unit.symbol_of(n.entity_a());
    if (!object_symbol)
        return refuse("a static local without a symbol");
    /* (a local static's reference members extend nothing) */
    static_root = {};
    if (reference)
        static_root = declared.initializer();
    if (per_thread)
        return thread_static(n, g, object_symbol.index, constant, destructor,
                             s);
    Value guard = b->symbol_address(g.guard);
    /* (the four bytes the first is in: this little-endian) */
    Value seen =
        b->atomic_load({.address = guard, .scalar = Scalar::I32, .align = 4});
    Value first = b->binary(Binary::And, seen, b->integer(vir::Type::I32, 0xff),
                            false, false);
    Label unmade = b->label(), mine = b->label(), done = b->label();
    b->branch_if(first, done, unmade);
    b->place(unmade);
    Signature acquire;
    acquire.result(Scalar::I32);
    acquire.parameter(Scalar::Ptr);
    Value acquired = b->call(b->symbol_address(g.acquire), acquire, &guard, 1,
                             Scalar::I32, true);
    b->branch_if(acquired, mine, done);
    b->place(mine);
    Value object = b->symbol_address(object_symbol.index);
    Value aborted;
    if (r.exceptions && g.abort)
        aborted = guard;
    if (!static_object(n.entity_a(), declared.initializer(), g, object, aborted,
                       constant, destructor, s))
        return false;
    Signature release;
    release.parameter(Scalar::Ptr);
    b->call(b->symbol_address(g.release), release, &guard, 1, Scalar::Ptr,
            false);
    b->branch(done);
    b->place(done);
    return true;
}

/* [ext:gnu_attributes] cleanup: the function is called with the variable's
   address when its scope is left, before its destructor */
bool Emitter::attribute_cleanup(EntityIndex variable, EntityIndex function)
{
    if ((variable == named_return && named_return) ||
        (!inlined.empty() && inlined.back().named == variable))
        return refuse("a cleanup attribute on a named return object");
    const Entity &f = a.entity_table[function];
    if (!tries.empty() && !function_cannot_throw(f))
        return refuse("a cleanup function that may throw");
    SymbolIndex symbol = r.unit.symbol_of(function);
    if (!symbol)
        return refuse("a cleanup function without a symbol");
    Value object;
    for (size_t i = locals.size(); i-- > 0 && !object;)
        if (locals[i].entity == variable)
            object = locals[i].place.address;
    if (!object)
        return refuse("a variable with a cleanup attribute");
    cleanups.append({.object = object,
                     .destructor = {},
                     .function_throws = !function_cannot_throw(f),
                     .function = symbol.index});
    return true;
}

bool Emitter::declaration(const SemanticNode &n)
{
    if (!declared_variable(n))
        return false;
    const Entity &x = a.entity_table[n.entity_a()];
    if (!x.automatic_variable() || !x.details().gnu_cleanup)
        return true;
    return attribute_cleanup(n.entity_a(), x.details().gnu_cleanup);
}

bool Emitter::declared_variable(const SemanticNode &n)
{
    auto declared = n.as<SemanticNode::Kind::DeclarationStatement>();
    const Entity &x = a.entity_table[n.entity_a()];
    /* [ext:clang_vla] a typedef or alias of a variably modified type
       evaluates its bounds here */
    if (x.kind == Entity::Kind::TypedefName)
        return evaluate_bounds(x.type);
    if (x.kind != Entity::Kind::Variable)
        return refuse("a declaration that is not of a variable");
    if (!x.automatic) {
        /* [stmt.dcl]/3: a static initialized before the program runs and
           never destroyed has no code: its symbol holds its value */
        QualifiedType element;
        bool needs_code =
            a.element_destructor(x.type, element) ||
            !constants.static_initialized(n.entity_a(), declared.initializer());
        /* (one no path reaches has no guard, as clang makes none) */
        return !needs_code || b->is_terminated() || guarded_static(n);
    }
    if (a.variable_length_array(x.type)) {
        if (x.details().gnu_cleanup)
            return refuse("a variable with a cleanup attribute");
        if (declared.initializer())
            return refuse("an initialized variable length array");
        return variable_array(n.entity_a(), x.type);
    }
    if (a.has_variable_bound(x.type) && !evaluate_bounds(x.type))
        return false;
    /* [basic.scope.pdecl]/1: the variable is in scope in its own
       initializer */
    Local l;
    if (!add_local(n.entity_a(), x.type, l))
        return false;
    bool inline_named =
        !inlined.empty() && inlined.back().named == n.entity_a();
    bool named = inline_named || (named_return && n.entity_a() == named_return);
    QualifiedType returned;
    /* destroyed if an exception leaves, not on return */
    EntityIndex unwound;
    if (named && r.exceptions)
        unwound = a.index_of(a.element_destructor(x.type, returned));
    if (unwound && record(x.type).kind != Type::Kind::ClassType)
        return refuse("a named return object an exception would destroy");
    if (inline_named ||
        (named && result_argument.passing.kind == Passing::Kind::Result)) {
        Value object = result_object;
        if (inline_named)
            object = inlined.back().result.address;
        /* (the caller's buffer has the type's alignment alone) */
        if (l.place.align > align_of(x.type))
            return refuse("an over-aligned named return object");
        locals.back().place.address = object;
        l.place.address = object;
    }
    if (named)
        named_object = {.at = l.place.address, .align = l.place.align};
    /* (an object is zeros before its constructor too, as clang) */
    bool zeroed = auto_zeroed(x);
    if (zeroed && l.object) {
        uint64_t size = a.size_of_type(x.type);
        if (size)
            b->fill(l.place.address, l.place.align, 0, size);
    } else if (zeroed && !declared.initializer()) {
        b->store(l.place, b->convert(b->integer(vir::Type::I32, 0), Scalar::I32,
                                     l.place.scalar));
    }
    if (l.object) {
        Address at = {.at = l.place.address, .align = l.place.align};
        if (declared.initializer()) {
            FullExpression initializer(*this);
            extended_members.clear();
            extend_members(declared.initializer());
            extend_arrays = true;
            bool ok = initialize(at, x.type, declared.initializer());
            extend_arrays = false;
            extended_members.clear();
            if (!ok || !initializer.end())
                return false;
        }
        /* (no initializer: [dcl.init]/7.3, nothing is done; a constructor
           that runs is a construct node) */
        QualifiedType element;
        EntityIndex d = a.index_of(a.element_destructor(x.type, element));
        if (d && named && !named_inner) {
            named_destroyed = true;
            named_destructor = d;
        }
        Cleanup c;
        if (d && named && named_inner && cleanup_of(x.type, at.at, c)) {
            /* (not on the return, which has built it in the result) */
            named_flag = b->slot(1, 1);
            temporary_flags.append(named_flag);
            b->store({.address = named_flag, .scalar = Scalar::U8, .align = 1},
                     b->integer(vir::Type::I32, 1));
            c.flag = named_flag;
            named_pad_flag = b->slot(1, 1);
            temporary_flags.append(named_pad_flag);
            b->store(
                {.address = named_pad_flag, .scalar = Scalar::U8, .align = 1},
                b->integer(vir::Type::I32, 1));
            pad_flags.append({.normal = named_flag.id, .pad = named_pad_flag});
            cleanups.append(c);
        } else if ((unwound || !named) && cleanup_of(x.type, at.at, c)) {
            c.eh_only = named;
            cleanups.append(c);
        }
        return true;
    }
    if (!declared.initializer())
        return true;
    /* ([class.temporary]/6: a temporary a reference binds to lives on: no
       full-expression for one) */
    if (l.reference) {
        SemanticIndex target = declared.initializer();
        if (node(target).kind == SemanticNode::Kind::BindReference)
            target =
                node(target).as<SemanticNode::Kind::BindReference>().operand();
        /* (a subobject bound extends the whole temporary) */
        SemanticIndex whole = bound_temporary(target);
        if (node(whole).category == ValueCategory::Prvalue)
            target = whole;
        const SemanticNode &o = node(target);
        /* the temporary bound is extended and the others of the
           initializer are not; a call's result extends none */
        if ((o.category == ValueCategory::Prvalue &&
             (in_memory(o.type) || record(o.type).kind == Type::Kind::Array)) ||
            o.kind == SemanticNode::Kind::Call) {
            FullExpression initializer(*this);
            extending = target;
            extend_arrays = o.kind != SemanticNode::Kind::Call;
            Value bound = reference(declared.initializer());
            extend_arrays = false;
            bool missed(extending);
            extending = {};
            if (!bound)
                return false;
            QualifiedType element;
            if (missed && o.category == ValueCategory::Prvalue &&
                a.element_destructor(o.type, element))
                return refuse("a temporary with a destructor");
            b->store(l.place, bound);
            return initializer.end();
        }
        /* (what is bound is no temporary of its own: those of the
           initializer end with it) */
        FullExpression initializer(*this);
        Value bound = reference(declared.initializer());
        if (!bound)
            return false;
        b->store(l.place, bound);
        return initializer.end();
    }
    FullExpression initializer(*this);
    Value v = value(declared.initializer());
    if (!v)
        return false;
    b->store(l.place, v);
    return initializer.end();
}

bool Emitter::condition(SemanticIndex index, Label if_true, Label if_false)
{
    if (node(index).kind == SemanticNode::Kind::ConditionDeclaration) {
        /* [stmt.pre]/5: the variable, then the condition on it */
        const SemanticNode &d = node(index);
        auto declared = d.as<SemanticNode::Kind::ConditionDeclaration>();
        if (!declaration(node(declared.declaration())))
            return false;
        index = declared.condition();
    }
    const SemanticNode &n = node(index);
    Scalar s = Scalar::I64;
    if (!scalar_of(n.type, s))
        return refuse("a condition that is not a scalar");
    uint64_t folded = 0;
    if (folded_comparison(index, folded)) {
        if (folded)
            b->branch(if_true);
        else
            b->branch(if_false);
        return true;
    }
    if (node(index).kind == SemanticNode::Kind::LogicalAnd ||
        node(index).kind == SemanticNode::Kind::LogicalOr)
        return logical_condition(index, if_true, if_false);
    /* (a condition inside an expression is part of that one) */
    if (full_expression) {
        Value part = value(index);
        if (!part)
            return false;
        b->branch_if(truth(part, s), if_true, if_false);
        return true;
    }
    FullExpression whole(*this);
    Value v = value(index);
    if (!v)
        return false;
    v = truth(v, s);
    if (!whole.end())
        return false;
    b->branch_if(v, if_true, if_false);
    return true;
}

/* a && b or a || b as a condition: each operand branches to the targets, as clang, instead of
   a bool temporary tested after (heapsort's j < ir && ra[j] < ra[j + 1]); temporaries the
   operands made are destroyed once, where the two paths meet on that bool */
bool Emitter::logical_condition(SemanticIndex index, Label if_true,
                                Label if_false)
{
    if (full_expression)
        return branch_on(index, if_true, if_false);
    FullExpression whole(*this);
    const size_t mark = cleanups.size();
    Label yes = b->label(), no = b->label();
    if (!branch_on(index, yes, no))
        return false;
    if (cleanups.size() == mark) {
        b->place(yes);
        b->branch(if_true);
        b->place(no);
        b->branch(if_false);
        return whole.end();
    }
    Label done;
    Place slot;
    temporary(Scalar::Bool, done, slot);
    b->place(yes);
    b->store(slot, b->integer(vir::Type::I32, 1));
    b->branch(done);
    b->place(no);
    b->store(slot, b->integer(vir::Type::I32, 0));
    b->branch(done);
    b->place(done);
    Value v = b->load(slot);
    if (!whole.end())
        return false;
    b->branch_if(v, if_true, if_false);
    return true;
}

/* operand n of a condition, inside its full-expression: && and || branch on each operand
   ([expr.log.and], [expr.log.or]: the second only when the first does not decide) */
bool Emitter::branch_on(SemanticIndex index, Label if_true, Label if_false)
{
    const SemanticNode &n = node(index);
    if (n.kind == SemanticNode::Kind::LogicalAnd ||
        n.kind == SemanticNode::Kind::LogicalOr) {
        Counted conditionally(branches);
        /* (read before the operands: folding can add semantic nodes and move n) */
        SemanticIndex lhs = {}, rhs = {};
        if (n.kind == SemanticNode::Kind::LogicalAnd) {
            auto both = n.as<SemanticNode::Kind::LogicalAnd>();
            lhs = both.left();
            rhs = both.right();
        } else {
            auto either = n.as<SemanticNode::Kind::LogicalOr>();
            lhs = either.left();
            rhs = either.right();
        }
        Label second = b->label();
        bool first = false;
        if (n.kind == SemanticNode::Kind::LogicalAnd)
            first = branch_on(lhs, second, if_false);
        else
            first = branch_on(lhs, if_true, second);
        if (!first)
            return false;
        b->place(second);
        return branch_on(rhs, if_true, if_false);
    }
    Scalar s = Scalar::I64;
    if (!scalar_of(n.type, s))
        return refuse("a condition that is not a scalar");
    if (uint64_t folded = 0; folded_comparison(index, folded)) {
        if (folded)
            b->branch(if_true);
        else
            b->branch(if_false);
        return true;
    }
    Value v = value(index);
    if (!v)
        return false;
    b->branch_if(truth(v, s), if_true, if_false);
    return true;
}

/* ---- expressions ---- */

/* v as an i32 0 or 1: [conv.bool], a bool already is */
Value Emitter::truth(Value v, Scalar s)
{
    if (s == Scalar::Bool)
        return v;
    Value zero;
    if (s == Scalar::Ptr)
        zero = b->integer(vir::Type::Ptr, 0);
    else if (s == Scalar::F32 || s == Scalar::F64)
        zero = b->floating(v.type, 0);
    else
        zero = b->integer(v.type, 0);
    /* (a NaN is true: fcmp une) */
    return b->compare(Compare::Ne, v, zero, false);
}

bool Emitter::vtable_pointer_stores(const SemanticNode &n)
{
    auto stored = n.as<SemanticNode::Kind::VtablePointerStore>();
    EntityIndex k = n.entity_b();
    Optional<const DynamicClass &> d = a.dynamic_of(k);
    bool virtual_bases = a.entity_table[k].details().virtual_base_count != 0;
    if (!d || (virtual_bases && !r.variant))
        return refuse("virtual table pointers of a class with virtual bases");
    /* [abi:vtable-ctor]: a base object variant stores what its VTT has,
       the primary pointer first, and finds a group in a virtual base
       through that table's vbase offset */
    bool from_vtt = r.variant == 2 && virtual_bases &&
                    k == a.entity_table[r.function].enclosing;
    Value self = value(stored.object());
    if (!self)
        return false;
    for (uint32_t g = 0; g < d->group_count; g++) {
        const VtableGroup &group = a.vtable_groups[d->first_group + g];
        uint32_t index = UINT32_MAX;
        if (from_vtt)
            index = r.unit.vtt_group(k, g);
        Value point;
        if (index != UINT32_MAX) {
            point = b->load(
                {.address = b->offset(vtt_parameter, int64_t{index} * 8),
                 .scalar = Scalar::Ptr,
                 .align = 8});
        } else {
            int64_t offset = 0;
            SymbolIndex symbol = r.unit.address_point(k, g, &offset);
            if (!symbol)
                return refuse("a virtual table not emitted");
            point = b->offset(b->symbol_address(symbol.index), offset);
        }
        Value where;
        if (from_vtt && group.in_virtual_base) {
            where = vbase_adjusted(self, k, group.in_virtual_base);
            if (!where)
                return false;
            where =
                b->offset(where, static_cast<int64_t>(group.offset_in_virtual));
        } else {
            where = b->offset(self, static_cast<int64_t>(group.offset));
        }
        b->store({.address = where, .scalar = Scalar::Ptr, .align = 8}, point);
    }
    uint32_t shared = UINT32_MAX;
    if (from_vtt)
        shared = VtableLayout{a}.primary_virtual_vtt_index(k);
    if (shared != UINT32_MAX) {
        Value point =
            b->load({.address = b->offset(vtt_parameter, int64_t{shared} * 8),
                     .scalar = Scalar::Ptr,
                     .align = 8});
        Value where =
            vbase_adjusted(self, k, VtableLayout{a}.primary_virtual_class(k));
        if (!where)
            return false;
        b->store({.address = where, .scalar = Scalar::Ptr, .align = 8}, point);
    }
    return true;
}

bool Emitter::discard(SemanticIndex index)
{
    const SemanticNode &n = node(index);
    if (n.kind == SemanticNode::Kind::ThrowException)
        return throw_expression(n);
    if (n.category != ValueCategory::Prvalue) {
        /* [impl.clang] a discarded name of a std::type_info object or of
           an internal variable refers to it: clang emits it */
        /* (not in an internal function, which may be dropped with its
           reference) */
        if (n.kind == SemanticNode::Kind::Entity &&
            a.entity_table[r.function].linkage_of_name ==
                Entity::Linkage::External) {
            const Entity &named = a.entity_table[n.entity_a()];
            if (named.kind == Entity::Kind::Variable && !named.automatic &&
                (named.details().typeinfo_of ||
                 named.linkage_of_name == Entity::Linkage::Internal)) {
                SymbolIndex symbol = r.unit.symbol_of(n.entity_a());
                if (symbol)
                    r.unit.keep_symbol(symbol);
            }
            /* (and a function template's specialization, used, is
               defined) */
            if (named.kind == Entity::Kind::Function && named.instantiation) {
                SymbolIndex symbol = r.unit.symbol_of(n.entity_a());
                if (symbol)
                    r.unit.keep_symbol(symbol);
            }
        }
        /* an object of class or array type: its address is evaluated */
        Scalar kept = Scalar::I64;
        if (!scalar_of(n.type, kept)) {
            Address x;
            return address_of(index, x);
        }
        Place p;
        if (!place(index, p))
            return false;
        /* [expr.context]/2: a discarded id-expression, subscript, member
           access or indirection of a volatile scalar is read (as clang) */
        Scalar s = Scalar::I64;
        SemanticIndex last = index;
        while (node(last).kind == SemanticNode::Kind::Binary &&
               static_cast<PreprocessingOpOrPunc>(node(last).op) ==
                   PreprocessingOpOrPunc::Comma)
            last = node(last).as<SemanticNode::Kind::Binary>().right();
        SemanticNode::Kind form = node(last).kind;
        bool read_form = form == SemanticNode::Kind::Indirection ||
                         form == SemanticNode::Kind::Entity ||
                         form == SemanticNode::Kind::Member ||
                         form == SemanticNode::Kind::Subscript;
        if (read_form && p.is_volatile && piece_of(n.type, s))
            b->load(p);
        return true;
    }
    if (n.kind == SemanticNode::Kind::VaArg) {
        /* the list moves past it */
        Address from;
        return va_argument(n, from);
    }
    if (n.kind == SemanticNode::Kind::Construct) {
        if (!n.as<SemanticNode::Kind::Construct>().object()) {
            Address made;
            return materialize(index, made);
        }
        Address x;
        if (!address_of(n.as<SemanticNode::Kind::Construct>().object(), x))
            return false;
        Value vtt =
            subobject_vtt(n.as<SemanticNode::Kind::Construct>().object());
        return !*why && construct(n, x.at, vtt);
    }
    if (n.kind == SemanticNode::Kind::Call && in_memory(n.type))
        return call(n).id != 0;
    if (n.kind == SemanticNode::Kind::DeleteObject)
        return delete_object(n);
    if (n.kind == SemanticNode::Kind::VtablePointerStore)
        return vtable_pointer_stores(n);
    if (n.kind == SemanticNode::Kind::Destroy) {
        Address x;
        if (!address_of(n.as<SemanticNode::Kind::Destroy>().object(), x))
            return false;
        Value vtt = subobject_vtt(n.as<SemanticNode::Kind::Destroy>().object());
        return !*why && destroy(x.at, n.entity_b(), vtt);
    }
    if ((vector(n.type) || wide(n.type) ||
         record(n.type).kind == Type::Kind::Complex) &&
        n.kind != SemanticNode::Kind::Assignment &&
        n.kind != SemanticNode::Kind::Comma) {
        Address x;
        return materialize(index, x);
    }
    /* [conv.rval]/1: a discarded class prvalue's temporary */
    if (in_memory(n.type) && (n.kind == SemanticNode::Kind::MemberPointer ||
                              n.kind == SemanticNode::Kind::Conversion ||
                              n.kind == SemanticNode::Kind::InitializerList ||
                              n.kind == SemanticNode::Kind::Conditional)) {
        Address x;
        return materialize(index, x);
    }
    const Type &t = record(n.type);
    Scalar scalar = Scalar::I64;
    if (!scalar_of(n.type, scalar) &&
        (in_memory(n.type) || t.kind == Type::Kind::Array)) {
        /* [expr.comma]/1: both operands, in order */
        if (n.kind == SemanticNode::Kind::Comma)
            return discard(n.as<SemanticNode::Kind::Comma>().left()) &&
                   discard(n.as<SemanticNode::Kind::Comma>().right());
        if (n.kind == SemanticNode::Kind::Zero ||
            n.kind == SemanticNode::Kind::StatementExpression ||
            n.kind == SemanticNode::Kind::InitializerList) {
            Address x;
            return materialize(index, x);
        }
    }
    if (t.kind == Type::Kind::Fundamental &&
        t.fundamental == FundamentalType::Void) {
        if (n.kind == SemanticNode::Kind::Call)
            return call(n).id != 0 || !*why;
        if (n.kind == SemanticNode::Kind::Conversion &&
            n.conversion() == ConversionKind::ToVoid)
            return discard(n.as<SemanticNode::Kind::Conversion>().operand());
        if (n.kind == SemanticNode::Kind::StatementExpression)
            return statement_expression(n, [&] {
                return discard(
                    n.as<SemanticNode::Kind::StatementExpression>().result());
            });
        /* [expr.comma]/1 */
        if (n.kind == SemanticNode::Kind::Comma)
            return discard(n.as<SemanticNode::Kind::Comma>().left()) &&
                   discard(n.as<SemanticNode::Kind::Comma>().right());
        /* [expr.cond]/2: both operands void */
        if (n.kind == SemanticNode::Kind::Conditional &&
            n.as<SemanticNode::Kind::Conditional>().when_true()) {
            Counted conditionally(branches);
            Label then = b->label(), otherwise = b->label(), done = b->label();
            if (!condition(n.as<SemanticNode::Kind::Conditional>().condition(),
                           then, otherwise))
                return false;
            b->place(then);
            if (!discard(n.as<SemanticNode::Kind::Conditional>().when_true()))
                return false;
            b->branch(done);
            b->place(otherwise);
            if (!discard(n.as<SemanticNode::Kind::Conditional>().when_false()))
                return false;
            b->place(done);
            return true;
        }
        /* [expr.type.conv]/2: void() has no effect */
        if (n.kind == SemanticNode::Kind::Constant)
            return true;
        return refuse(semantic_kind_name(n.kind)); // TEMP
    }
    return value(index).id != 0;
}

bool Emitter::place(SemanticIndex index, Place &p)
{
    const SemanticNode &n = node(index);
    switch (n.kind) {
    case SemanticNode::Kind::Assignment:
        return assignment(n, p);
    case SemanticNode::Kind::Increment: {
        auto k = n.increment();
        if (k != IncrementKind::PreIncrement &&
            k != IncrementKind::PreDecrement)
            return refuse("a postfix increment as a glvalue");
        if (wide(n.type)) {
            Address object;
            if (!wide_increment(n, object, none_value))
                return false;
            p = {.address = object.at,
                 .scalar = Scalar::I8,
                 .align = object.align};
            return true;
        }
        return increment(n, p).id != 0;
    }
    default:
        break;
    }
    Scalar s = Scalar::I64;
    if (!scalar_of(n.type, s))
        return refuse("an object that is not a scalar");
    Address x;
    bool is_volatile = n.type.cv().has(cv_volatile);
    if (n.kind == SemanticNode::Kind::Member &&
        a.entity_table[n.entity_b()].bit_field) {
        bits_wanted = true;
        if (!member(n, x))
            return false;
        if (!bit_field_place(n.entity_b(), x, s, is_volatile, p))
            return refuse("a bit-field of an odd shape");
        return true;
    }
    if (!address_of(index, x))
        return false;
    p = {.address = x.at,
         .scalar = s,
         .align = x.align,
         .is_volatile = is_volatile};
    return true;
}

/* [class.bit] the place of bit-field m, held as an s, at x, its first byte;
   false: a shape not built */
bool Emitter::bit_field_place(EntityIndex m, const Address &x, Scalar s,
                              bool is_volatile, Place &p)
{
    const Entity &f = a.entity_table[m];
    uint64_t at = f.details().bit_offset;
    uint64_t bits = f.details().bit_width;
    uint64_t start = at / 8;
    /* (only the field's own bytes are accessed, [intro.memory]/3) */
    uint64_t bytes = (at % 8 + bits + 7) / 8;
    if (!bits || bits > ::codegen::gen::scalar_size(s) * 8 || bytes > 8)
        return false;
    uint32_t align = 1;
    if (is_volatile) {
        volatile_unit(m, s, start, bytes);
        if ((bytes == 2 || bytes == 4 || bytes == 8) && !(start % bytes) &&
            align_of(a.entity_table[f.enclosing].type) >= bytes)
            align = static_cast<uint32_t>(bytes);
    }
    Value address = x.at;
    if (start != at / 8)
        address = b->offset(x.at, static_cast<int64_t>(start) -
                                      static_cast<int64_t>(at / 8));
    p = {.address = address,
         .scalar = s,
         .align = align,
         .is_volatile = is_volatile,
         .shift = static_cast<uint8_t>(at - start * 8),
         .width = static_cast<uint8_t>(bits),
         .unit = static_cast<uint8_t>(bytes)};
    return true;
}

/* [impl.clang] the bytes [start, start + bytes) a volatile
   bit-field is accessed in: on AAPCS64 its declared type's aligned container
   where no member that is not a bit-field lies in it; else the run of
   adjacent bit-fields ([intro.memory]/3) if that is an integer's size */
void Emitter::volatile_unit(EntityIndex m, Scalar s, uint64_t &start,
                            uint64_t &bytes) const
{
    const Entity &f = a.entity_table[m];
    const Entity &c = a.entity_table[f.enclosing];
    uint64_t at = f.details().bit_offset;
    uint64_t end = at + f.details().bit_width;
    if (r.target == vir::Target::A64Linux && !c.details().dynamic) {
        uint64_t size = ::codegen::gen::scalar_size(s);
        uint64_t first = at / (size * 8) * size;
        bool fits =
            end <= (first + size) * 8 && first + size <= a.size_of_type(c.type);
        for (sema::Field other : a.members_of(c)) {
            const Entity &o = a.entity_table[other];
            if (!o.bit_field && o.details().offset < first + size &&
                o.details().offset + a.size_of_type(o.type) > first)
                fits = false;
            /* [intro.memory]/3: a zero-width one ends the location */
            if (o.bit_field && !o.details().bit_width &&
                o.details().bit_offset > first * 8 &&
                o.details().bit_offset < (first + size) * 8)
                fits = false;
        }
        if (fits) {
            start = first;
            bytes = size;
            return;
        }
    }
    /* a union's members overlap: no run; the field's bytes rounded up to
       an integer's size, where the union holds that */
    if (c.union_) {
        uint64_t whole = std::bit_ceil(bytes);
        if (start + whole <= a.size_of_type(c.type))
            bytes = whole;
        return;
    }
    uint64_t low = 0, high = 0;
    bool found = false;
    for (sema::Field other : a.members_of(c)) {
        const Entity &o = a.entity_table[other];
        if (!o.bit_field || !o.details().bit_width) {
            if (found)
                break;
            high = 0;
            continue;
        }
        if (!high)
            low = o.details().bit_offset / 8;
        high = (o.details().bit_offset + o.details().bit_width + 7) / 8;
        found = found || other == m;
    }
    if (found && (high - low == 1 || high - low == 2 || high - low == 4 ||
                  high - low == 8)) {
        start = low;
        bytes = high - low;
    }
}

uint64_t Emitter::copy_size(QualifiedType t) const
{
    const Type &k = record(t);
    if (k.kind != Type::Kind::ClassType)
        return a.size_of_type(t);
    /* [intro.object]/8: an empty class's byte may be another object's;
       [abi:pod]: a base subobject's tail padding a derived class's member */
    if (a.empty_class(a.class_of(k.entity)))
        return 0;
    return a.entity_table[k.entity].details().data_size;
}

bool Emitter::thread_object(EntityIndex e, Value &at, bool &wrapped)
{
    ThreadAccess access;
    if (!r.unit.thread_access(e, &access))
        return refuse("a thread-local variable without a symbol");
    wrapped = access.wrapper != 0;
    if (!access.wrapper) {
        at = b->thread_address(access.symbol, access.model);
        return true;
    }
    /* [basic.stc.thread]: the wrapper runs the initialization, which may
       throw */
    Signature wrapper;
    wrapper.result(Scalar::Ptr);
    Label pad;
    if (r.exceptions && !unwind_pad(pad))
        return refuse("a call that may throw where an exception needs a "
                      "landing pad");
    b->unwind_to(pad);
    at = b->call(b->symbol_address(access.wrapper), wrapper, Scalar::Ptr, true);
    b->unwind_to({});
    return true;
}

bool Emitter::address_of(SemanticIndex index, Address &x)
{
    if (Optional<const Saved &> kept = saved_node(index);
        kept && kept->address.at) {
        x = kept->address;
        return true;
    }
    const SemanticNode &n = node(index);
    if (n.kind == SemanticNode::Kind::Conversion &&
        n.conversion() == ConversionKind::TypeIdentification) {
        /* [expr.typeid]/3, [abi:vtable-components]: the std::type_info of
           the most derived object is the virtual table's typeinfo pointer,
           the word before its first virtual function; (a null glvalue's
           std::bad_typeid is not thrown yet) */
        Address object;
        if (!address_of(n.as<SemanticNode::Kind::Conversion>().operand(),
                        object))
            return false;
        Value table =
            b->load({.address = object.at, .scalar = Scalar::Ptr, .align = 8});
        Value info = b->load({.address = b->offset(table, int64_t{-8}),
                              .scalar = Scalar::Ptr,
                              .align = 8});
        x = {.at = info, .align = 8};
        return true;
    }
    switch (n.kind) {
    case SemanticNode::Kind::Entity: {
        EntityIndex e = n.entity_a();
        for (size_t i = locals.size(); i-- > 0;) {
            const Local &l = locals[i];
            if (l.entity != e)
                continue;
            if (!l.reference || l.object) {
                x = {.at = l.place.address, .align = l.place.align};
                return true;
            }
            /* [expr.prim.id.unqual]/2: a reference names the object it
               refers to */
            x = {.at = b->load(l.place), .align = align_of(l.referee)};
            return true;
        }
        const Entity &v = a.entity_table[e];
        if (n.op || v.automatic ||
            (v.kind != Entity::Kind::Variable &&
             v.kind != Entity::Kind::Function))
            return refuse("a name of an object that is not a local scalar");
        /* [basic.def.odr]/4: a reference usable in constant expressions
           is not odr-used: its name is the object it is bound to */
        if (v.kind == Entity::Kind::Variable)
            if (SemanticIndex referent =
                    constants.constant_reference_referent(e))
                return address_of(referent, x);
        /* a wrapper returns what a reference refers to */
        bool wrapped = false;
        if (v.kind == Entity::Kind::Variable &&
            (v.c11_thread_local || v.cxx_thread_local)) {
            if (!thread_object(e, x.at, wrapped))
                return false;
            x.align = std::max(align_of(v.type), v.details().alignment);
        } else {
            SymbolIndex symbol = r.unit.symbol_of(e);
            if (!symbol)
                return refuse("a variable without a symbol");
            x = {.at = b->symbol_address(symbol.index),
                 .align = align_of(v.type)};
        }
        QualifiedType to;
        if (referee_of(v.type, to) && wrapped) {
            x.align = align_of(to);
        } else if (referee_of(v.type, to)) {
            Place held = {.address = x.at,
                          .scalar = Scalar::Ptr,
                          .align = align_of(v.type)};
            x = {.at = b->load(held), .align = align_of(to)};
        }
        return true;
    }
    case SemanticNode::Kind::Indirection: {
        auto indirection_node = n.as<SemanticNode::Kind::Indirection>();
        if (node(indirection_node.operand()).category ==
                ValueCategory::Prvalue &&
            in_memory(node(indirection_node.operand()).type)) {
            /* [conv.rval]: the temporary a base subobject is taken of */
            return materialize(indirection_node.operand(), x);
        }
        Value address = value(indirection_node.operand());
        if (!address)
            return false;
        x = {.at = address, .align = align_of(n.type)};
        return true;
    }
    case SemanticNode::Kind::ExceptionObject:
        /* [except.handle]/10; a pointer is what __cxa_begin_catch gave
           itself ([abi:eh-2.5.1]) */
        if (!caught)
            return refuse("an exception object outside a handler");
        x = {.at = caught, .align = align_of(n.type)};
        if (record(n.type).kind == Type::Kind::Pointer) {
            x = {.at = b->slot(8, 8), .align = 8};
            b->store({.address = x.at, .scalar = Scalar::Ptr, .align = 8},
                     caught);
        }
        return true;
    case SemanticNode::Kind::StringLiteral:
    case SemanticNode::Kind::PredefinedName: {
        uint32_t symbol = r.unit.string_of(index);
        x = {.at = b->symbol_address(symbol),
             .align = align_of(record(n.type).operand)};
        return true;
    }
    case SemanticNode::Kind::DefaultArgument: {
        auto default_argument_node =
            n.as<SemanticNode::Kind::DefaultArgument>();
        CallSite site(*this, n);
        return address_of(default_argument_node.initializer(), x);
    }
    case SemanticNode::Kind::ComplexPart: {
        auto complex_part_node = n.as<SemanticNode::Kind::ComplexPart>();
        if (n.op > 1 || !complex(node(complex_part_node.operand()).type))
            return refuse("a part of this complex");
        if (!address_of(complex_part_node.operand(), x))
            return false;
        uint64_t at = n.op * a.size_of_type(n.type);
        x = {.at = b->offset(x.at, static_cast<int64_t>(at)),
             .align = align_at(x.align, at)};
        return true;
    }
    case SemanticNode::Kind::Member:
        return member(n, x);
    case SemanticNode::Kind::MemberPointerAccess: {
        auto member_pointer_access_node =
            n.as<SemanticNode::Kind::MemberPointerAccess>();
        /* [expr.mptr.oper]: the object's address moved by the offset */
        if (record(n.type).kind == Type::Kind::Function)
            return refuse("a call through a pointer to member function");
        Value object = value(member_pointer_access_node.object());
        if (!object)
            return false;
        Value offset = value(member_pointer_access_node.pointer());
        if (!offset)
            return false;
        /* (Microsoft's offset is four bytes) */
        Scalar held = Scalar::I64;
        if (scalar_of(node(member_pointer_access_node.pointer()).type, held) &&
            held == Scalar::I32)
            offset = b->convert(offset, Scalar::I32, Scalar::I64);
        x = {.at = b->offset(object, offset), .align = align_of(n.type)};
        return true;
    }
    case SemanticNode::Kind::CompoundLiteral: {
        auto compound_literal_node =
            n.as<SemanticNode::Kind::CompoundLiteral>();
        /* [expr.type.conv]: the object of a braced list */
        size_t listed = static_literals.size();
        for (size_t i = 0; i < static_literals.size() && static_context; i++)
            if (static_literals[i] == index) {
                listed = i;
                break;
            }
        if (listed != static_literals.size()) {
            /* [class.temporary]/6: it lives as the static does */
            const StaticGuard &g = *static_context;
            static_literals[listed] = {};
            uint32_t destroyer = 0;
            Value at = next_static_temporary(destroyer, index, true);
            if (!at)
                return false;
            x = {.at = at, .align = align_of(n.type)};
            if (!initialize(x, n.type, compound_literal_node.initializer()))
                return false;
            if (destroyer) {
                if (!g.atexit || !g.dso_handle)
                    return refuse(
                        "a static's destructor without a registration");
                register_destructor(g, destroyer,
                                    b->integer(vir::Type::Ptr, 0));
            }
            return true;
        }
        bool extended = take_extended(index);
        if (!extended && !can_destroy_temporary(n.type))
            return refuse("a temporary with a destructor");
        x = temporary_object(n.type);
        if (!initialize(x, n.type, compound_literal_node.initializer()))
            return false;
        auto mark = cleanups.size();
        temporary_made(n.type, x.at);
        if ((extended ||
             (extend_arrays && record(n.type).kind == Type::Kind::Array)) &&
            cleanups.size() > mark)
            cleanups.back().extended = true;
        return true;
    }
    case SemanticNode::Kind::Conditional: {
        auto conditional_node = n.as<SemanticNode::Kind::Conditional>();
        Counted conditionally(branches);
        if (n.category == ValueCategory::Prvalue)
            return materialize(index, x);
        /* [expr.cond]/4: the object either operand names */
        Place held = {
            .address = b->slot(8, 8), .scalar = Scalar::Ptr, .align = 8};
        if (!conditional_node.when_true()) {
            /* [ext:gnu_conditional_omitted] the first operand's object,
               its address taken once, when its value is nonzero */
            Scalar s = Scalar::I64;
            if (!scalar_of(n.type, s))
                return refuse("a conditional without a second operand");
            Address first, second;
            if (!address_of(conditional_node.omitted_operand(), first))
                return false;
            b->store(held, first.at);
            Label otherwise = b->label(), done = b->label();
            Value tested =
                b->load({.address = first.at,
                         .scalar = s,
                         .align = first.align,
                         .is_volatile = n.type.cv().has(cv_volatile)});
            b->branch_if(truth(tested, s), done, otherwise);
            b->place(otherwise);
            if (!address_of(conditional_node.when_false(), second))
                return false;
            b->store(held, second.at);
            b->place(done);
            x = {.at = b->load(held),
                 .align = std::min(first.align, second.align)};
            return true;
        }
        Label then = b->label(), otherwise = b->label(), done = b->label();
        if (!condition(conditional_node.condition(), then, otherwise))
            return false;
        b->place(then);
        Address one, two;
        if (!address_of(conditional_node.when_true(), one))
            return false;
        b->store(held, one.at);
        b->branch(done);
        b->place(otherwise);
        if (!address_of(conditional_node.when_false(), two))
            return false;
        b->store(held, two.at);
        b->place(done);
        uint32_t align = one.align;
        common::keep_min(align, two.align);
        x = {.at = b->load(held), .align = align};
        return true;
    }
    case SemanticNode::Kind::Subscript:
        if (bool_vector(
                node(n.as<SemanticNode::Kind::Subscript>().base()).type))
            return refuse("an assignment to a lane of a boolean vector");
        return subscript(n, x);
    case SemanticNode::Kind::Comma:
        if (!discard(n.as<SemanticNode::Kind::Comma>().left()))
            return false;
        return address_of(n.as<SemanticNode::Kind::Comma>().right(), x);
    case SemanticNode::Kind::Call: {
        /* a prvalue's temporary ([class.temporary]/2; a scalar's where a
           reference binds to it, [dcl.init.ref]/5.3) */
        if (n.category == ValueCategory::Prvalue) {
            if (in_memory(n.type))
                return materialize(index, x);
            Value at = reference(index);
            if (!at)
                return false;
            x = {.at = at, .align = align_of(n.type)};
            return true;
        }
        /* a call of a function returning a reference */
        Value v = call(n);
        if (!v)
            return false;
        x = {.at = v, .align = align_of(n.type)};
        return true;
    }
    case SemanticNode::Kind::Assignment:
    case SemanticNode::Kind::Increment: {
        Place p;
        if (!place(index, p))
            return false;
        x = {.at = p.address, .align = p.align};
        return true;
    }
    default:
        /* a class prvalue whose address is taken (a member call's object):
           its temporary, [class.temporary]/2 */
        if (n.category == ValueCategory::Prvalue && in_memory(n.type))
            return materialize(index, x);
        /* a scalar prvalue a cast to a reference names
           ([expr.static.cast]/4) */
        if (Scalar held = Scalar::I64;
            n.category == ValueCategory::Prvalue && scalar_of(n.type, held)) {
            Value at = reference(index);
            if (!at)
                return false;
            x = {.at = at, .align = align_of(n.type)};
            return true;
        }
        return refuse(semantic_kind_name(n.kind));
    }
}

bool Emitter::member(const SemanticNode &n, Address &x)
{
    auto member_node = n.as<SemanticNode::Kind::Member>();
    const Entity &m = a.entity_table[n.entity_b()];
    if (m.bit_field && !bits_wanted)
        return refuse("a bit-field");
    bits_wanted = false;
    Address object;
    if (node(member_node.object()).category == ValueCategory::Prvalue) {
        if (!materialize(member_node.object(), object))
            return false;
    } else if (!address_of(member_node.object(), object)) {
        return false;
    }
    /* [class.mem]/19: the member's offset in its class */
    x = {.at = b->offset(object.at, static_cast<int64_t>(m.details().offset)),
         .align = align_at(object.align, m.details().offset)};
    QualifiedType to;
    if (referee_of(m.type, to)) {
        /* (a reference member being initialized is the pointer itself) */
        if (referee_of(n.type, to))
            return true;
        /* [expr.ref]/6.1: a reference member is the object it refers to */
        Place held = {.address = x.at, .scalar = Scalar::Ptr, .align = x.align};
        x = {.at = b->load(held), .align = align_of(to)};
    }
    return true;
}

/* E2's value; of an __int128, its low word (an address has 64 bits) */
Value Emitter::subscript_index(SemanticIndex node_index)
{
    if (!is_int128(wide_kind(node(node_index).type)))
        return value(node_index);
    Address x;
    if (!wide_operand(node_index, x))
        return {};
    return word_at(x, 0);
}

bool Emitter::subscript(const SemanticNode &n, Address &x)
{
    auto subscript_node = n.as<SemanticNode::Kind::Subscript>();
    /* [expr.sub]/2: E1[E2] is *((E1)+(E2)) */
    Scalar index = Scalar::I64;
    Wide wide_index = wide_kind(node(subscript_node.index()).type);
    if (is_int128(wide_index)) {
        index = Scalar::U64;
        if (wide_index == Wide::Signed128)
            index = Scalar::I64;
    } else if (!scalar_of(node(subscript_node.index()).type, index)) {
        return refuse("a subscript that is not an integer");
    }
    if (vector(node(subscript_node.base()).type)) {
        /* [ext:gnu_vector_size] a lane of the vector object */
        Address object;
        if (node(subscript_node.base()).category == ValueCategory::Prvalue) {
            if (!materialize(subscript_node.base(), object))
                return false;
        } else if (!address_of(subscript_node.base(), object)) {
            return false;
        }
        Value i = subscript_index(subscript_node.index());
        if (!i)
            return false;
        Scalar wide = Scalar::U64;
        if (::codegen::gen::scalar_is_signed(index))
            wide = Scalar::I64;
        uint64_t lane = a.size_of_type(n.type);
        Value bytes =
            b->binary(::codegen::gen::Binary::Mul, b->convert(i, index, wide),
                      b->integer(vir::Type::I64, static_cast<int64_t>(lane)),
                      false, false);
        x = {.at = b->offset(object.at, bytes),
             .align = align_at(object.align, lane)};
        return true;
    }
    Value p = value(subscript_node.base());
    if (!p)
        return false;
    Value i = subscript_index(subscript_node.index());
    if (!i)
        return false;
    Value at = advance(p, node(subscript_node.base()).type, i, index, false);
    if (!at)
        return false;
    x = {.at = at, .align = align_of(n.type)};
    return true;
}

Value Emitter::advance(Value p, QualifiedType t, Value count,
                       Scalar count_scalar, bool subtract)
{
    const Type &k = record(t);
    if (k.kind != Type::Kind::Pointer)
        return refused("arithmetic on what is not a pointer");
    uint64_t size = a.size_of_type(k.operand);
    Value bytes;
    if (a.has_variable_bound(k.operand))
        bytes = bytes_of(k.operand);
    if (!size && !bytes)
        return refused("arithmetic on a pointer to an incomplete type");
    Scalar wide = Scalar::U64;
    if (::codegen::gen::scalar_is_signed(count_scalar))
        wide = Scalar::I64;
    Value n = b->convert(count, count_scalar, wide);
    if (subtract)
        n = b->negate(n);
    if (!bytes && size != 1)
        bytes = b->integer(vir::Type::I64, static_cast<int64_t>(size));
    if (bytes)
        n = b->binary(::codegen::gen::Binary::Mul, n, bytes, true, false);
    return b->offset(p, n);
}

Value Emitter::runtime_call(Runtime h, Wide result,
                            Optional<const Address &> into, Scalar s,
                            const Operand &first,
                            Optional<const Operand &> second)
{
    bool x64 = r.target == vir::Target::X8664linux;
    Signature signature;
    Passing returned;
    if (r.windows)
        signature.microsoft();
    if (result != Wide::None) {
        returned = passing_of(result, x64, true, r.windows);
        signature.result(returned);
    } else {
        signature.result(s);
    }
    std::array<Value, 8> words;
    uint32_t count = 0;
    auto add = [&](const Operand &o) {
        if (o.wide == Wide::None) {
            signature.parameter(o.scalar);
            words[count++] = b->to_piece(o.v, o.scalar);
            return;
        }
        Passing p = passing_of(o.wide, x64, false, r.windows);
        signature.parameter(p);
        if (p.kind == Passing::Kind::Memory) {
            words[count++] = o.at.at;
            return;
        }
        b->load_pieces(p, o.at.at, o.at.align, &words[count]);
        count += p.pieces;
    };
    add(first);
    if (second)
        add(*second);
    Value callee = b->symbol_address(::codegen::gen::runtime_reference(h));
    if (result == Wide::None)
        return b->call(callee, signature, words.data(), count, s, true);
    std::array<Value, 4> pieces;
    b->call(callee, signature, words.data(), count, &returned, pieces.data());
    b->store_pieces(returned, into->at, into->align, pieces.data());
    return into->at;
}

Value Emitter::word_at(const Address &x, uint32_t i)
{
    return b->load({.address = b->offset(x.at, int64_t{i} * 8),
                    .scalar = Scalar::U64,
                    .align = align_at(x.align, uint64_t{i} * 8)});
}

void Emitter::store_words(const Address &x, Value low, Value high)
{
    b->store({.address = x.at, .scalar = Scalar::U64, .align = x.align}, low);
    b->store({.address = b->offset(x.at, 8),
              .scalar = Scalar::U64,
              .align = align_at(x.align, 8)},
             high);
}

/* SPEC-vir.md 7.6.2: the half at x exactly as a float or double */
Value Emitter::half_to_float(Wide w, const Address &x, Scalar to)
{
    Value v;
    if (w == Wide::Half && r.target == vir::Target::X8664linux) {
        v = runtime_call(Runtime::Extendhfsf2, Wide::None, none_value,
                         Scalar::F32, {.wide = w, .at = x});
    } else {
        Value held =
            b->load({.address = x.at, .scalar = Scalar::U16, .align = x.align});
        if (w == Wide::Half)
            return b->half_extend(held, ::codegen::gen::scalar_type(to));
        v = b->bitcast(op(Binary::Shl, held, b->integer(vir::Type::I32, 16)),
                       vir::Type::F32);
    }
    return b->convert(v, Scalar::F32, to);
}

bool Emitter::round_half(const Address &out, Wide w, Value v, Scalar from)
{
    bool twice = from == Scalar::F64;
    if (w == Wide::Half && r.target != vir::Target::X8664linux) {
        b->store({.address = out.at, .scalar = Scalar::U16, .align = out.align},
                 b->half_round(v));
        return true;
    }
    Runtime h = Runtime::Truncsfbf2;
    if (w == Wide::Half && twice)
        h = Runtime::Truncdfhf2;
    else if (w == Wide::Half)
        h = Runtime::Truncsfhf2;
    else if (twice)
        h = Runtime::Truncdfbf2;
    runtime_call(h, w, out, from, {.v = v, .scalar = from});
    return true;
}

bool Emitter::wide_from_scalar(const Address &out, Wide to, Value v,
                               Scalar from)
{
    if (from == Scalar::Ptr)
        return refuse("a conversion of a pointer to a wide type");
    bool floating = ::codegen::gen::scalar_is_float(from);
    bool is_signed = ::codegen::gen::scalar_is_signed(from);
    uint32_t size = ::codegen::gen::scalar_size(from);
    Operand operand = {.v = v, .scalar = from};
    if (is_int128(to)) {
        if (floating) {
            Runtime h = Runtime::Fixsfti;
            if (to == Wide::Signed128 && from == Scalar::F64)
                h = Runtime::Fixdfti;
            else if (to == Wide::Unsigned128 && from == Scalar::F32)
                h = Runtime::Fixunssfti;
            else if (to == Wide::Unsigned128)
                h = Runtime::Fixunsdfti;
            runtime_call(h, to, out, from, operand);
            return true;
        }
        Scalar extended = Scalar::U64;
        if (is_signed)
            extended = Scalar::I64;
        Value low = b->convert(v, from, extended);
        Value high = word(0);
        if (is_signed)
            high = b->binary(Binary::Shr, low, word(63), true, false);
        store_words(out, low, high);
        return true;
    }
    if (to == Wide::Half || to == Wide::Bfloat) {
        if (floating)
            return round_half(out, to, v, from);
        /* (through float: exact for a half, whose range ends below
           float's precision; not for every bf16) */
        if (to == Wide::Bfloat && size > 2)
            return refuse("a conversion of a wide integer to bf16");
        return round_half(out, to, b->convert(v, from, Scalar::F32),
                          Scalar::F32);
    }
    if (to == Wide::X87) {
        if (floating) {
            b->x87(vir::Type::Void, out.at, v,
                   vir::x87_operand(vir::X87Op::FromFloat));
            return true;
        }
        Value signed_value = b->convert(v, from, Scalar::I64);
        b->x87(vir::Type::Void, out.at, signed_value,
               vir::x87_operand(vir::X87Op::FromInt));
        if (!is_signed && size == 8) {
            /* (the top bit set: it was read as negative, 2**64 less) */
            Label negative = b->label(), done = b->label();
            b->branch_if(b->compare(Compare::Lt, signed_value, word(0), true),
                         negative, done);
            b->place(negative);
            Value power = x87_power_of_two(64);
            b->x87(vir::Type::Void, out.at, power,
                   vir::x87_operand(vir::X87Op::Add));
            b->branch(done);
            b->place(done);
        }
        return true;
    }
    Runtime h = Runtime::Extendsftf2;
    if (from == Scalar::F64) {
        h = Runtime::Extenddftf2;
    } else if (!floating && size <= 4) {
        Scalar promoted = Scalar::U32;
        h = Runtime::Floatunsitf;
        if (is_signed) {
            promoted = Scalar::I32;
            h = Runtime::Floatsitf;
        }
        operand = {.v = b->convert(v, from, promoted), .scalar = promoted};
    } else if (!floating) {
        h = Runtime::Floatunditf;
        if (is_signed)
            h = Runtime::Floatditf;
    }
    runtime_call(h, to, out, from, operand);
    return true;
}

Value Emitter::wide_truth(const Address &x, Wide w)
{
    if (w == Wide::X87)
        return b->x87(vir::Type::I32, x.at, x.at,
                      vir::x87_operand(vir::X87Op::Test));
    if (w == Wide::Half || w == Wide::Bfloat) {
        Value held =
            b->load({.address = x.at, .scalar = Scalar::U16, .align = x.align});
        return b->compare(
            Compare::Ne,
            op(Binary::And, held, b->integer(vir::Type::I32, 0x7fff)),
            b->integer(vir::Type::I32, 0), false);
    }
    Value high = word_at(x, 1);
    /* (binary128: every bit but the sign) */
    if (w == Wide::Quad)
        high = op(Binary::Shl, high, word(1));
    return b->compare(Compare::Ne, op(Binary::Or, word_at(x, 0), high), word(0),
                      false);
}

/* the address of a 16-byte slot holding 2**bits as an x87 value (bits 63 or
   64: two copies of 2**62 added) */
Value Emitter::x87_power_of_two(uint32_t bits)
{
    Value power = b->slot(16, 16);
    b->x87(vir::Type::Void, power, b->integer(vir::Type::I64, int64_t{1} << 62),
           vir::x87_operand(vir::X87Op::FromInt));
    for (uint32_t at = 62; at < bits; at++)
        b->x87(vir::Type::Void, power, power,
               vir::x87_operand(vir::X87Op::Add));
    return power;
}

Value Emitter::wide_to_scalar(const Address &x, Wide from, Scalar to)
{
    if (to == Scalar::Bool)
        return wide_truth(x, from);
    if (to == Scalar::Ptr)
        return refused("a conversion of a wide type to a pointer");
    bool floating = ::codegen::gen::scalar_is_float(to);
    bool is_signed = ::codegen::gen::scalar_is_signed(to);
    uint32_t size = ::codegen::gen::scalar_size(to);
    Operand operand = {.wide = from, .at = x};
    auto called = [&](Runtime h, Scalar s) {
        return runtime_call(h, Wide::None, none_value, s, operand);
    };
    if (is_int128(from)) {
        if (!floating)
            return b->convert(word_at(x, 0), Scalar::U64, to);
        Runtime h = Runtime::Floattisf;
        if (from == Wide::Signed128 && to == Scalar::F64)
            h = Runtime::Floattidf;
        else if (from == Wide::Unsigned128 && to == Scalar::F32)
            h = Runtime::Floatuntisf;
        else if (from == Wide::Unsigned128)
            h = Runtime::Floatuntidf;
        return called(h, to);
    }
    if (r.target == vir::Target::X8664linux && to == Scalar::U64 &&
        from == Wide::X87) {
        /* fistp is signed: from 2**63 up, convert x - 2**63 and add it back */
        Value scratch = b->slot(16, 16);
        Value half = x87_power_of_two(63);
        Value lower = b->x87(vir::Type::I64, x.at, scratch,
                             vir::x87_operand(vir::X87Op::ToInt, 8));
        Value shifted = b->slot(16, 16);
        b->copy(shifted, 16, x.at, x.align, 16);
        b->x87(vir::Type::Void, shifted, half,
               vir::x87_operand(vir::X87Op::Subtract));
        Value upper = b->x87(vir::Type::I64, shifted, scratch,
                             vir::x87_operand(vir::X87Op::ToInt, 8));
        upper = op(Binary::Add, upper, word(uint64_t{1} << 63));
        Value above =
            b->x87(vir::Type::I32, x.at, half,
                   vir::x87_operand(vir::X87Op::Compare,
                                    static_cast<uint32_t>(Compare::Ge)));
        return b->convert(choose(above, upper, lower), Scalar::U64, to);
    }
    if (from == Wide::Half || from == Wide::Bfloat) {
        if (floating)
            return half_to_float(from, x, to);
        return b->convert(half_to_float(from, x, Scalar::F32), Scalar::F32, to);
    }
    if (from == Wide::X87) {
        Value scratch = b->slot(16, 16);
        if (floating)
            return b->x87(::codegen::gen::scalar_type(to), x.at, scratch,
                          vir::x87_operand(vir::X87Op::ToFloat));
        /* (the widths fistp stores, as LLVM's: SPEC-vir.md 7.6.3) */
        uint32_t width = 8;
        if (is_signed && size <= 2)
            width = 2;
        else if (size <= 2 || (is_signed && size == 4))
            width = 4;
        vir::Type result = vir::Type::I32;
        Scalar held = Scalar::I32;
        if (width == 8) {
            result = vir::Type::I64;
            held = Scalar::I64;
        }
        return b->convert(b->x87(result, x.at, scratch,
                                 vir::x87_operand(vir::X87Op::ToInt, width)),
                          held, to);
    }
    if (to == Scalar::F32)
        return called(Runtime::Trunctfsf2, to);
    if (to == Scalar::F64)
        return called(Runtime::Trunctfdf2, to);
    if (size == 8) {
        if (is_signed)
            return called(Runtime::Fixtfdi, to);
        return called(Runtime::Fixunstfdi, to);
    }
    Runtime h = Runtime::Fixunstfsi;
    Scalar held = Scalar::U32;
    if (is_signed) {
        h = Runtime::Fixtfsi;
        held = Scalar::I32;
    }
    return b->convert(called(h, held), held, to);
}

bool Emitter::wide_convert(const Address &out, Wide to, const Address &x,
                           Wide from)
{
    if (to == from || (is_int128(to) && is_int128(from))) {
        uint64_t size = passing_of(to, false, false).size;
        b->copy(out.at, out.align, x.at, x.align, size);
        return true;
    }
    Operand operand = {.wide = from, .at = x};
    auto called = [&](Runtime h) {
        runtime_call(h, to, out, Scalar::I32, operand);
        return true;
    };
    auto by_sign = [&](Wide w, Runtime is_signed, Runtime is_unsigned) {
        if (w == Wide::Signed128)
            return called(is_signed);
        return called(is_unsigned);
    };
    if (from == Wide::Half || from == Wide::Bfloat) {
        /* (exact through float) */
        return wide_from_scalar(out, to, half_to_float(from, x, Scalar::F32),
                                Scalar::F32);
    }
    if (to == Wide::Half) {
        if (from == Wide::Quad)
            return called(Runtime::Trunctfhf2);
        if (from == Wide::X87)
            return called(Runtime::Truncxfhf2);
        return wide_from_scalar(out, to, wide_to_scalar(x, from, Scalar::F32),
                                Scalar::F32);
    }
    if (to == Wide::Bfloat) {
        if (from == Wide::Quad)
            return called(Runtime::Trunctfbf2);
        if (from == Wide::X87)
            return called(Runtime::Truncxfbf2);
        return refuse("a conversion of a wide integer to bf16");
    }
    if (is_int128(from)) {
        if (to == Wide::Quad)
            return by_sign(from, Runtime::Floattitf, Runtime::Floatuntitf);
        return by_sign(from, Runtime::Floattixf, Runtime::Floatuntixf);
    }
    if (is_int128(to)) {
        if (from == Wide::Quad)
            return by_sign(to, Runtime::Fixtfti, Runtime::Fixunstfti);
        return by_sign(to, Runtime::Fixxfti, Runtime::Fixunsxfti);
    }
    if (to == Wide::Quad)
        return called(Runtime::Extendxftf2);
    return called(Runtime::Trunctfxf2);
}

bool Emitter::wide_operand(SemanticIndex index, Address &x)
{
    return vector_operand(index, x);
}

bool Emitter::wide_converted(const Address &out, Wide to, SemanticIndex index)
{
    QualifiedType source = node(index).type;
    if (Wide from = wide_kind(source); from != Wide::None) {
        Address x;
        return wide_operand(index, x) && wide_convert(out, to, x, from);
    }
    Scalar from = Scalar::I64;
    if (!scalar_of(source, from))
        return refuse("a conversion from a type that is not a scalar");
    Value v = value(index);
    return v && wide_from_scalar(out, to, v, from);
}

Value Emitter::shift_count(SemanticIndex index)
{
    if (wide(node(index).type)) {
        Address x;
        if (!is_int128(wide_kind(node(index).type)) || !wide_operand(index, x))
            return refused("a shift by this wide type");
        return b->convert(word_at(x, 0), Scalar::U64, Scalar::I32);
    }
    Scalar s = Scalar::I64;
    if (!scalar_of(node(index).type, s))
        return refused("an operand that is not a scalar");
    Value v = value(index);
    if (!v)
        return {};
    return b->convert(v, s, Scalar::I32);
}

bool Emitter::wide_apply(const Address &out, Wide w, PreprocessingOpOrPunc o,
                         const Address &x, const Address &y, Value count)
{
    Operand first = {.wide = w, .at = x}, second = {.wide = w, .at = y};
    auto called = [&](Runtime h) {
        runtime_call(h, w, out, Scalar::I32, first, second);
        return true;
    };
    if (is_int128(w)) {
        if (o == PreprocessingOpOrPunc::LessLess ||
            o == PreprocessingOpOrPunc::GreaterGreater) {
            wide_shift(out, w, o == PreprocessingOpOrPunc::LessLess, x, count);
            return true;
        }
        if (o == PreprocessingOpOrPunc::Slash) {
            if (w == Wide::Signed128)
                return called(Runtime::Divti3);
            return called(Runtime::Udivti3);
        }
        if (o == PreprocessingOpOrPunc::Percent) {
            if (w == Wide::Signed128)
                return called(Runtime::Modti3);
            return called(Runtime::Umodti3);
        }
        Value xl = word_at(x, 0), xh = word_at(x, 1);
        Value yl = word_at(y, 0), yh = word_at(y, 1);
        auto carried = [&](Value l, Value than) {
            return b->convert(b->compare(Compare::Lt, l, than, false),
                              Scalar::U32, Scalar::U64);
        };
        Value low, high;
        switch (o) {
        case PreprocessingOpOrPunc::Plus: {
            low = op(Binary::Add, xl, yl);
            auto first_operand_8232 = op(Binary::Add, xh, yh);
            auto second_operand_8232 = carried(low, xl);
            high = op(Binary::Add, first_operand_8232, second_operand_8232);
            break;
        }
        case PreprocessingOpOrPunc::Minus: {
            low = op(Binary::Sub, xl, yl);
            auto first_operand_8238 = op(Binary::Sub, xh, yh);
            auto second_operand_8238 = carried(xl, yl);
            high = op(Binary::Sub, first_operand_8238, second_operand_8238);
            break;
        }
        case PreprocessingOpOrPunc::Star: {
            low = op(Binary::Mul, xl, yl);
            Value first_operand_8219 = b->multiply_high(xl, yl, false);
            Value first_operand_8220 = op(Binary::Mul, xl, yh);
            Value second_operand_8220 = op(Binary::Mul, xh, yl);
            Value second_operand_8219 =
                op(Binary::Add, first_operand_8220, second_operand_8220);
            high = op(Binary::Add, first_operand_8219, second_operand_8219);
            break;
        }
        case PreprocessingOpOrPunc::Ampersand:
            low = op(Binary::And, xl, yl);
            high = op(Binary::And, xh, yh);
            break;
        case PreprocessingOpOrPunc::Bar:
            low = op(Binary::Or, xl, yl);
            high = op(Binary::Or, xh, yh);
            break;
        case PreprocessingOpOrPunc::Caret:
            low = op(Binary::Xor, xl, yl);
            high = op(Binary::Xor, xh, yh);
            break;
        default:
            return refuse("an operator on a wide fundamental type");
        }
        store_words(out, low, high);
        return true;
    }
    Runtime quad = Runtime::Addtf3;
    vir::X87Op x87 = vir::X87Op::Add;
    switch (o) {
    case PreprocessingOpOrPunc::Plus:
        break;
    case PreprocessingOpOrPunc::Minus:
        quad = Runtime::Subtf3;
        x87 = vir::X87Op::Subtract;
        break;
    case PreprocessingOpOrPunc::Star:
        quad = Runtime::Multf3;
        x87 = vir::X87Op::Multiply;
        break;
    case PreprocessingOpOrPunc::Slash:
        quad = Runtime::Divtf3;
        x87 = vir::X87Op::Divide;
        break;
    default:
        return refuse("an operator on a wide fundamental type");
    }
    if (w == Wide::Quad)
        return called(quad);
    if (w == Wide::X87) {
        b->copy(out.at, out.align, x.at, x.align, 16);
        b->x87(vir::Type::Void, out.at, y.at, vir::x87_operand(x87));
        return true;
    }
    auto first_operand_8297 = half_to_float(w, x, Scalar::F32);
    auto second_operand_8297 = half_to_float(w, y, Scalar::F32);
    Value result =
        arithmetic(o, first_operand_8297, second_operand_8297, Scalar::F32);
    return result && round_half(out, w, result, Scalar::F32);
}

/* [expr.shift]: an __int128 shifted by count (0 to 127), without branches */
void Emitter::wide_shift(const Address &out, Wide w, bool left,
                         const Address &x, Value count)
{
    Value low = word_at(x, 0), high = word_at(x, 1);
    Value by = b->convert(count, Scalar::I32, Scalar::U64);
    Value within = op(Binary::And, by, word(63));
    Value whole =
        b->compare(Compare::Ne, op(Binary::And, by, word(64)), word(0), false);
    Value rest = op(Binary::Sub, word(63), within);
    auto arithmetic_right = [&](Value v, Value n) {
        return b->binary(Binary::Shr, v, n, w == Wide::Signed128, false);
    };
    if (left) {
        Value carried = op(Binary::Shr, op(Binary::Shr, low, word(1)), rest);
        Value shifted = op(Binary::Shl, low, within);
        Value upper = op(Binary::Or, op(Binary::Shl, high, within), carried);
        Value low_word = choose(whole, word(0), shifted);
        Value high_word = choose(whole, shifted, upper);
        store_words(out, low_word, high_word);
        return;
    }
    Value carried = op(Binary::Shl, op(Binary::Shl, high, word(1)), rest);
    Value shifted = arithmetic_right(high, within);
    Value lower = op(Binary::Or, op(Binary::Shr, low, within), carried);
    Value filled = word(0);
    if (w == Wide::Signed128)
        filled = arithmetic_right(high, word(63));
    Value low_word = choose(whole, shifted, lower);
    Value high_word = choose(whole, filled, shifted);
    store_words(out, low_word, high_word);
}

Value Emitter::wide_compare(Compare c, Wide w, const Address &x,
                            const Address &y)
{
    if (w == Wide::X87)
        return b->x87(
            vir::Type::I32, x.at, y.at,
            vir::x87_operand(vir::X87Op::Compare, static_cast<uint32_t>(c)));
    if (w == Wide::Half || w == Wide::Bfloat) {
        Value left = half_to_float(w, x, Scalar::F32);
        Value right = half_to_float(w, y, Scalar::F32);
        return b->compare(c, left, right, true);
    }
    if (w == Wide::Quad) {
        static constexpr std::array helpers = {Runtime::Eqtf2, Runtime::Netf2,
                                               Runtime::Lttf2, Runtime::Letf2,
                                               Runtime::Gttf2, Runtime::Getf2};
        Operand second = {.wide = w, .at = y};
        Value result =
            runtime_call(helpers[static_cast<size_t>(c)], Wide::None,
                         none_value, Scalar::I32, {.wide = w, .at = x}, second);
        return b->compare(c, result, b->integer(vir::Type::I32, 0), true);
    }
    Value xl = word_at(x, 0), xh = word_at(x, 1);
    Value yl = word_at(y, 0), yh = word_at(y, 1);
    if (c == Compare::Eq || c == Compare::Ne) {
        Value low_differs = op(Binary::Xor, xl, yl);
        Value high_differs = op(Binary::Xor, xh, yh);
        return b->compare(c, op(Binary::Or, low_differs, high_differs), word(0),
                          false);
    }
    Compare strict = Compare::Gt;
    if (c == Compare::Lt || c == Compare::Le)
        strict = Compare::Lt;
    Value above = b->compare(strict, xh, yh, w == Wide::Signed128);
    Value level = b->compare(Compare::Eq, xh, yh, false);
    Value below = b->compare(c, xl, yl, false);
    return op(Binary::Or, above, op(Binary::And, level, below));
}

/* [lex.fcon], [lex.icon]: as the C lowering's constants */
bool Emitter::wide_constant(const Address &out, Wide w, const SemanticNode &n)
{
    bool known = n.evaluation == Constness::Constant;
    if (is_int128(w)) {
        if (!known)
            return refuse("a constant whose value analysis does not know");
        Value high = word(0);
        if (w == Wide::Signed128 && static_cast<int64_t>(n.value) < 0)
            high = word(~uint64_t{0});
        store_words(out, word(n.value), high);
        return true;
    }
    if (w == Wide::Half || w == Wide::Bfloat) {
        if (!known)
            return refuse("a constant whose value analysis does not know");
        uint32_t half = 0;
        if (w == Wide::Half)
            half = half_storage_bits(n.value);
        else
            half = float_storage_bits(n.value) >> 16;
        b->store({.address = out.at, .scalar = Scalar::U16, .align = out.align},
                 b->integer(vir::Type::I32, half));
        return true;
    }
    int precision = 112;
    if (w == Wide::X87)
        precision = VSOFTFLOAT_X87_80;
    common::F128U q = 0;
    if (known) {
        double d = floating_value(n.value);
        if (d != d)
            return refuse("a NaN constant");
        q = common::softfloat_of_double(d);
    } else if (a.floating_literal_at(n.at)) {
        /* the lexer's exact value of a literal a double does not hold */
        const LiteralValue &literal = a.literal_value(n.at);
        q = (static_cast<common::F128U>(literal.wide_bits_high) << 64) |
            literal.wide_bits_low;
    } else {
        OwnedBuffer spelled;
        a.token_spelling(n.at, spelled.get());
        size_t length = spelled.size();
        while (length && (spelled.data()[length - 1] == 'l' ||
                          spelled.data()[length - 1] == 'L'))
            length--;
        if (!length || length == spelled.size())
            return refuse("a constant whose value analysis does not know");
        q = common::softfloat_parse_with_precision(spelled.data(), length,
                                                   precision);
    }
    store_quad(out, w, q);
    return true;
}

/* a long double (binary128 or x87) of the bits q */
void Emitter::store_quad(const Address &out, Wide w, common::F128U q)
{
    auto low = static_cast<uint64_t>(q);
    auto high = static_cast<uint64_t>(q >> 64);
    if (w == Wide::X87) {
        std::array<uint8_t, 10> bytes = {};
        common::softfloat_to_x87(q, bytes.data());
        high = 0;
        memcpy(&low, bytes.data(), 8);
        memcpy(&high, bytes.data() + 8, 2);
    }
    store_words(out, word(low), word(high));
}

/* [ext:gnu_library_builtins] the NaN a string literal argument of
   __builtin_nan or nans names, of fraction bits; false: not a literal that
   names one */
bool Emitter::nan_literal(SemanticIndex argument, int fraction, bool signaling,
                          common::F128U &q) const
{
    while (node(argument).kind == SemanticNode::Kind::Conversion)
        argument =
            node(argument).as<SemanticNode::Kind::Conversion>().operand();
    std::array<char, 64> text = {};
    return node(argument).kind == SemanticNode::Kind::StringLiteral &&
           asm_string(node(argument).at, text.data(), text.size()) &&
           strlen(text.data()) + 1 == a.size_of_type(node(argument).type) &&
           common::softfloat_nan_payload(text.data(), fraction, signaling, &q);
}

/* what of a wide object's initialization is not the objects' common one */
bool Emitter::wide_initialize(const Address &x, QualifiedType t,
                              SemanticIndex init, bool &handled)
{
    const SemanticNode &n = node(init);
    Wide w = wide_kind(t);
    handled = true;
    switch (n.kind) {
    case SemanticNode::Kind::Constant:
        return wide_constant(x, w, n);
    case SemanticNode::Kind::InitializerList: {
        auto initializer_list_node =
            n.as<SemanticNode::Kind::InitializerList>();
        if (!initializer_list_node.elements_count()) {
            b->fill(x.at, x.align, 0, copy_size(t));
            return true;
        }
        if (initializer_list_node.elements_count() != 1)
            return refuse("a list for what is not a class or array");
        return initialize(
            x, t, a.semantics.nodes(initializer_list_node.elements_first())[0]);
    }
    case SemanticNode::Kind::ComplexPart: {
        /* __real__ and __imag__ of a _Complex long double: the part's bytes */
        auto complex_part_node = n.as<SemanticNode::Kind::ComplexPart>();
        if (n.op > 1 || !complex(node(complex_part_node.operand()).type))
            return refuse("a part of this complex");
        Address from;
        if (!object_bytes(complex_part_node.operand(), from))
            return false;
        uint64_t at = n.op * a.size_of_type(n.type);
        copy_object(x,
                    {.at = b->offset(from.at, static_cast<int64_t>(at)),
                     .align = align_at(from.align, at)},
                    t);
        return true;
    }
    case SemanticNode::Kind::Increment: {
        Address object;
        return wide_increment(n, object, x);
    }
    case SemanticNode::Kind::Unary: {
        auto unary_node = n.as<SemanticNode::Kind::Unary>();
        auto o = preprocessing_op_or_punc_primary(n.operator_token());
        if (o == PreprocessingOpOrPunc::Plus)
            return initialize(x, t, unary_node.operand());
        Address from;
        if (!wide_operand(unary_node.operand(), from))
            return false;
        if (o == PreprocessingOpOrPunc::Tilde && is_int128(w)) {
            Value ones = word(~uint64_t{0});
            Value low_flipped = op(Binary::Xor, word_at(from, 0), ones);
            Value high_flipped = op(Binary::Xor, word_at(from, 1), ones);
            store_words(x, low_flipped, high_flipped);
            return true;
        }
        if (o != PreprocessingOpOrPunc::Minus)
            return refuse("a unary operator");
        if (is_int128(w)) {
            Address zero = temporary_object(t);
            store_words(zero, word(0), word(0));
            return wide_apply(x, w, PreprocessingOpOrPunc::Minus, zero, from,
                              {});
        }
        if (w == Wide::X87) {
            b->x87(vir::Type::Void, x.at, from.at,
                   vir::x87_operand(vir::X87Op::Negate));
            return true;
        }
        if (w == Wide::Quad) {
            Value first_operand_8481 = word_at(from, 0);
            Value second_operand_8481 =
                op(Binary::Xor, word_at(from, 1), word(uint64_t{1} << 63));
            store_words(x, first_operand_8481, second_operand_8481);
            return true;
        }
        Value held = b->load(
            {.address = from.at, .scalar = Scalar::U16, .align = from.align});
        b->store({.address = x.at, .scalar = Scalar::U16, .align = x.align},
                 op(Binary::Xor, held, b->integer(vir::Type::I32, 0x8000)));
        return true;
    }
    case SemanticNode::Kind::Binary: {
        auto binary_node = n.as<SemanticNode::Kind::Binary>();
        auto o = preprocessing_op_or_punc_primary(n.operator_token());
        Address left, right;
        Value count;
        if (wide_kind(node(binary_node.left()).type) != w)
            return refuse("an operator on a wide fundamental type");
        if (!wide_operand(binary_node.left(), left))
            return false;
        if (o == PreprocessingOpOrPunc::LessLess ||
            o == PreprocessingOpOrPunc::GreaterGreater) {
            count = shift_count(binary_node.right());
            if (!count)
                return false;
        } else if (wide_kind(node(binary_node.right()).type) != w) {
            return refuse("an operator on a wide fundamental type");
        } else if (!wide_operand(binary_node.right(), right)) {
            return false;
        }
        return wide_apply(x, w, o, left, right, count);
    }
    case SemanticNode::Kind::Conversion: {
        auto conversion_node = n.as<SemanticNode::Kind::Conversion>();
        auto kind = n.conversion();
        if (kind == ConversionKind::Integral ||
            kind == ConversionKind::Floating ||
            kind == ConversionKind::FloatingIntegral)
            return wide_converted(x, w, conversion_node.operand());
        if (kind != ConversionKind::LvalueToRvalue ||
            node(conversion_node.operand()).type.cv().has(cv_volatile) ||
            node(conversion_node.operand()).kind != SemanticNode::Kind::Entity)
            break;
        /* [basic.def.odr]/4: a constant's value, as the C lowering's read */
        const Entity &v =
            a.entity_table[node(conversion_node.operand()).entity_a()];
        if (v.kind != Entity::Kind::Variable)
            break;
        if (v.usable == Constness::Constant) {
            SemanticNode held = n;
            held.value = v.value;
            held.evaluation = Constness::Constant;
            return wide_constant(x, w, held);
        }
        if (v.wide_value) {
            common::UInt128 held = a.wide_variable_value(
                a.variable_of(node(conversion_node.operand()).entity_a()));
            store_words(x, word(static_cast<uint64_t>(held)),
                        word(static_cast<uint64_t>(held >> 64)));
            return true;
        }
        if (!v.automatic && v.linkage_of_name != Entity::Linkage::External &&
            v.type.cv().has(cv_const) && v.definition) {
            /* (a half's value is the analysis's exactly) */
            const SemanticNode &d = node(v.definition);
            if ((w == Wide::Half || w == Wide::Bfloat) &&
                d.category == ValueCategory::Prvalue &&
                d.evaluation == Constness::Constant && wide_kind(d.type) == w)
                return wide_constant(x, w, d);
        }
        break;
    }
    default:
        break;
    }
    handled = false;
    return true;
}

/* [expr.pre.incr], [expr.post.incr]: the object, and its old value to old */
bool Emitter::wide_increment(const SemanticNode &n, Address &object,
                             Optional<const Address &> old)
{
    auto increment_node = n.as<SemanticNode::Kind::Increment>();
    QualifiedType t = node(increment_node.operand()).type;
    Wide w = wide_kind(t);
    if (w == Wide::None || !address_of(increment_node.operand(), object))
        return refuse("an increment of this wide object");
    auto k = n.increment();
    Address before = temporary_object(t);
    b->copy(before.at, before.align, object.at, object.align, copy_size(t));
    Address one = temporary_object(t);
    if (is_int128(w))
        store_words(one, word(1), word(0));
    else if (!wide_from_scalar(one, w, b->floating(vir::Type::F32, 1),
                               Scalar::F32))
        return false;
    PreprocessingOpOrPunc o = PreprocessingOpOrPunc::Plus;
    if (k == IncrementKind::PreDecrement || k == IncrementKind::PostDecrement)
        o = PreprocessingOpOrPunc::Minus;
    if (!wide_apply(object, w, o, before, one, {}))
        return false;
    if (!old)
        return true;
    const Address *result = &object;
    if (k == IncrementKind::PostIncrement || k == IncrementKind::PostDecrement)
        result = &before;
    b->copy(old->at, old->align, result->at, result->align, copy_size(t));
    return true;
}

/* [expr.ass]/6: E1 op= E2 where one of the types is wide */
bool Emitter::wide_compound(const SemanticNode &n, Place &p)
{
    auto assignment_node = n.as<SemanticNode::Kind::Assignment>();
    QualifiedType target = node(assignment_node.left()).type;
    PreprocessingOpOrPunc o = PreprocessingOpOrPunc::Plus;
    if (!compound_operator(preprocessing_op_or_punc_primary(n.operator_token()),
                           o))
        return refuse("a compound assignment");
    bool shift = o == PreprocessingOpOrPunc::LessLess ||
                 o == PreprocessingOpOrPunc::GreaterGreater;
    Wide to = wide_kind(target), in = wide_kind(assignment_node.computation());
    Scalar computation = Scalar::I64, scalar = Scalar::I64;
    if (in == Wide::None &&
        !scalar_of(assignment_node.computation(), computation))
        return refuse("a compound assignment's computation type");
    if (to == Wide::None && !scalar_of(target, scalar))
        return refuse("a compound assignment's operand of another type");
    /* [expr.ass]/1: the right operand first */
    Address right;
    Value v, count;
    if (shift) {
        count = shift_count(assignment_node.right());
        if (!count)
            return false;
    } else if (in != Wide::None) {
        if (wide_kind(node(assignment_node.right()).type) != in ||
            !wide_operand(assignment_node.right(), right))
            return refuse("a compound assignment's operand of another type");
    } else {
        Scalar s = Scalar::I64;
        if (!scalar_of(node(assignment_node.right()).type, s) ||
            s != computation)
            return refuse("a compound assignment's operand of another type");
        v = value(assignment_node.right());
        if (!v)
            return false;
    }
    Address x;
    if (to != Wide::None) {
        if (!address_of(assignment_node.left(), x))
            return false;
        p = {.address = x.at, .scalar = Scalar::I8, .align = x.align};
    } else {
        if (!place(assignment_node.left(), p))
            return false;
    }
    if (in == Wide::None) {
        Value held;
        if (to != Wide::None)
            held = wide_to_scalar(x, to, computation);
        else
            held = b->convert(b->load(p), scalar, computation);
        if (!held)
            return false;
        if (shift)
            v = b->convert(count, Scalar::I32, computation);
        Value result = arithmetic(o, held, v, computation);
        if (!result)
            return false;
        if (to != Wide::None)
            return wide_from_scalar(x, to, result, computation);
        if (scalar == Scalar::Bool)
            b->store(p, truth(result, computation));
        else
            b->store(p, b->convert(result, computation, scalar));
        return true;
    }
    Address held = temporary_object(assignment_node.computation());
    if (to != Wide::None) {
        if (!wide_convert(held, in, x, to))
            return false;
    } else if (!wide_from_scalar(held, in, b->load(p), scalar)) {
        return false;
    }
    Address result = temporary_object(assignment_node.computation());
    if (!wide_apply(result, in, o, held, right, count))
        return false;
    if (to != Wide::None)
        return wide_convert(x, to, result, in);
    Value narrowed = wide_to_scalar(result, in, scalar);
    if (!narrowed)
        return false;
    b->store(p, narrowed);
    return true;
}

/* [expr.spaceship]/4-7: the comparison category's value of <=> on
   arithmetic, enumeration or pointer operands */
bool Emitter::three_way(const Address &x, QualifiedType t,
                        const SemanticNode &n)
{
    auto binary_node = n.as<SemanticNode::Kind::Binary>();
    EntityIndex category = record(t).entity;
    Optional<const SemanticAnalysis::OrderingCategory &> known =
        a.ordering_category_values(a.class_of(category));
    if (!known || !known->known)
        return refuse("a three-way comparison of this category");
    const Entity &c = a.entity_table[category];
    EntityIndex member = a.class_members[c.first_member];
    Scalar field = Scalar::I8;
    if (!scalar_of(a.entity_table[member].type, field))
        return refuse("a three-way comparison of this category");
    QualifiedType type = node(binary_node.left()).type;
    Wide w = wide_kind(type);
    Scalar s = Scalar::I64;
    Value left, right;
    Address first, second;
    if (w != Wide::None) {
        if (wide_kind(node(binary_node.right()).type) != w ||
            !wide_operand(binary_node.left(), first) ||
            !wide_operand(binary_node.right(), second))
            return refuse("a three-way comparison");
    } else {
        Scalar other = Scalar::I64;
        if (!scalar_of(type, s) ||
            !scalar_of(node(binary_node.right()).type, other) || s != other)
            return refuse("a three-way comparison");
        left = value(binary_node.left());
        if (!left)
            return false;
        right = value(binary_node.right());
        if (!right)
            return false;
    }
    auto compare = [&](Compare how) {
        if (w != Wide::None)
            return wide_compare(how, w, first, second);
        return b->compare(how, left, right,
                          ::codegen::gen::scalar_is_signed(s));
    };
    auto of = [&](int i) {
        return b->integer(vir::Type::I32, known->values[i]);
    };
    /* less, equal, greater, unordered */
    Value chosen = choose(compare(Compare::Gt), of(2), of(3));
    auto first_operand_8760 = compare(Compare::Eq);
    auto second_operand_8760 = of(1);
    chosen = choose(first_operand_8760, second_operand_8760, chosen);
    auto first_operand_8763 = compare(Compare::Lt);
    auto second_operand_8763 = of(0);
    chosen = choose(first_operand_8763, second_operand_8763, chosen);
    b->fill(x.at, x.align, 0, copy_size(t));
    auto offset = static_cast<int64_t>(a.entity_table[member].details().offset);
    Value stored_at = b->offset(x.at, offset);
    Value stored = b->convert(chosen, Scalar::I32, field);
    b->store({.address = stored_at,
              .scalar = field,
              .align = align_at(x.align, static_cast<uint64_t>(offset))},
             stored);
    return true;
}

bool Emitter::initialize(const Address &x, QualifiedType t, SemanticIndex init)
{
    /* a placement argument kept for the pad: copied from where it was made */
    if (Optional<const Saved &> kept = saved_node(init);
        kept && kept->address.at && record(t).kind == Type::Kind::ClassType &&
        node(init).category == ValueCategory::Prvalue) {
        copy_object(x, kept->address, t);
        return true;
    }
    const SemanticNode &n = node(init);
    Scalar s = Scalar::I64;
    QualifiedType to;
    if (referee_of(t, to)) {
        Value v = reference(init);
        if (!v)
            return false;
        b->store({.address = x.at, .scalar = Scalar::Ptr, .align = x.align}, v);
        return true;
    }
    if (scalar_of(t, s)) {
        Value v = value(init);
        if (!v)
            return false;
        b->store({.address = x.at,
                  .scalar = s,
                  .align = x.align,
                  .is_volatile = t.cv().has(cv_volatile)},
                 v);
        return true;
    }
    /* [ext:clang_atomic] initialized as the value type, not atomically */
    if (atomic_of(t, s))
        return initialize(x, record(t).operand, init);
    if (volatile_wide(t)) {
        Address made = temporary_object(unqualified(t));
        if (!initialize(made, unqualified(t), init))
            return false;
        volatile_copy(x, made, a.size_of_type(t));
        return true;
    }
    if (complex(t)) {
        bool handled = false;
        bool ok = complex_initialize(x, t, init, handled);
        if (handled)
            return ok;
    }
    if (member_function_pointer(t)) {
        /* (the initializer's own type may be a base's pointer: the size of
           what is stored is the destination's) */
        uint64_t outer_size = member_function_size;
        member_function_size = a.size_of_type(t);
        bool ok = initialize_member_function(x, init);
        member_function_size = outer_size;
        return ok;
    }
    if (wide(t)) {
        bool handled = false;
        bool ok = wide_initialize(x, t, init, handled);
        if (handled)
            return ok;
    }
    switch (n.kind) {
    case SemanticNode::Kind::Binary:
    case SemanticNode::Kind::LogicalAnd:
    case SemanticNode::Kind::LogicalOr: {
        auto op = preprocessing_op_or_punc_primary(n.operator_token());
        if (n.kind == SemanticNode::Kind::LogicalAnd)
            op = PreprocessingOpOrPunc::AmpersandAmpersand;
        if (n.kind == SemanticNode::Kind::LogicalOr)
            op = PreprocessingOpOrPunc::BarBar;
        if (op == PreprocessingOpOrPunc::Spaceship &&
            record(t).kind == Type::Kind::ClassType)
            return three_way(x, t, n);
        return vector_binary(x, t, op, n.children()[0], n.children()[1]);
    }
    case SemanticNode::Kind::Unary:
        return vector_unary(
            x, t, preprocessing_op_or_punc_primary(n.operator_token()),
            n.as<SemanticNode::Kind::Unary>().operand());
    case SemanticNode::Kind::VectorShuffle:
        return vector_builtin(x, t, n);
    case SemanticNode::Kind::Zero: {
        /* [dcl.init]/6: zero-initialization (a null pointer to data
           member is not all zero bytes; an empty class has no bytes of
           its own) */
        if (a.holds_data_member_pointer(t)) {
            /* the bytes zero, then each pointer to a data member -1 */
            OwnedArray<NullMemberPointer> nulls;
            if (!null_member_pointers(t, 0, nulls))
                return refuse("a zero-initialized pointer to data member");
            b->fill(x.at, x.align, 0, copy_size(t));
            for (const NullMemberPointer &null : nulls) {
                vir::Type width = vir::Type::I64;
                Scalar scalar = Scalar::I64;
                if (null.size == 4) {
                    width = vir::Type::I32;
                    scalar = Scalar::I32;
                }
                b->store({.address = b->offset(x.at, word(null.offset)),
                          .scalar = scalar,
                          .align = align_at(x.align, null.offset)},
                         b->integer(width, -1));
            }
            return true;
        }
        b->fill(x.at, x.align, 0, copy_size(t));
        return true;
    }
    case SemanticNode::Kind::Construct: {
        auto construct_node = n.as<SemanticNode::Kind::Construct>();
        if (construct_node.object())
            return refuse("a construction of another object");
        if (record(t).kind != Type::Kind::Array)
            return construct(n, x.at);
        /* [dcl.init]/7.2: each element, first to last */
        QualifiedType element = t;
        while (record(element).kind == Type::Kind::Array)
            element = record(element).operand;
        uint64_t step = a.size_of_type(element);
        if (!step)
            return refuse("an array of an element of no size");
        uint64_t count = a.size_of_type(t) / step;
        Value index = b->slot(8, 8);
        Place at = {.address = index, .scalar = Scalar::I64, .align = 8};
        b->store(at, b->integer(vir::Type::I64, 0));
        Label head = b->label(), body = b->label(), done = b->label();
        b->place(head);
        Value i = b->load(at);
        b->branch_if(
            b->compare(::codegen::gen::Compare::Lt, i,
                       b->integer(vir::Type::I64, static_cast<int64_t>(count)),
                       false),
            body, done);
        b->place(body);
        Value offset =
            b->binary(::codegen::gen::Binary::Mul, i,
                      b->integer(vir::Type::I64, static_cast<int64_t>(step)),
                      false, false);
        auto mark = cleanups.size();
        Cleanup c;
        if (cleanup_of(element, x.at, c)) {
            c.step = step;
            c.built = index;
            c.eh_only = true;
            cleanups.append(c);
        }
        {
            /* [class.temporary]/5: a default argument's temporaries are
               destroyed before the next element */
            FullExpression one(*this);
            if (!construct(n, b->offset(x.at, offset)) || !one.end())
                return false;
        }
        forget(mark, [](const Cleanup &made) { return made.eh_only; });
        b->store(at, b->binary(::codegen::gen::Binary::Add, i,
                               b->integer(vir::Type::I64, 1), false, false));
        b->branch(head);
        b->place(done);
        return true;
    }
    case SemanticNode::Kind::Conversion: {
        auto conversion_node = n.as<SemanticNode::Kind::Conversion>();
        if (n.conversion() == ConversionKind::BitCast) {
            Address source;
            if (!object_bytes(conversion_node.operand(), source))
                return false;
            copy_object(x, source, t);
            return true;
        }
        if (n.conversion() == ConversionKind::VectorCast) {
            Address source;
            if (!object_bytes(conversion_node.operand(), source))
                return false;
            copy_object(x, source, t);
            return true;
        }
        if (n.conversion() == ConversionKind::VectorSplat) {
            /* [ext:clang_ext_vector_type] the scalar once, in every lane */
            Scalar element = Scalar::I64;
            if (!vector(t) || !scalar_of(record(t).operand, element))
                return refuse("a conversion");
            Value v = value(conversion_node.operand());
            if (!v)
                return false;
            uint64_t step = ::codegen::gen::scalar_size(element);
            for (uint64_t at = 0; at < a.size_of_type(t); at += step)
                b->store({.address = b->offset(x.at, static_cast<int64_t>(at)),
                          .scalar = element,
                          .align = align_at(x.align, at)},
                         v);
            return true;
        }
        if (n.conversion() == ConversionKind::ArrayToPointer &&
            record(t).kind == Type::Kind::Array) {
            /* [class.copy.assign]/13.2: an array of bytewise-assigned
               elements, from the source array */
            if (node(conversion_node.operand()).type.cv().has(cv_volatile) ||
                t.cv().has(cv_volatile))
                return refuse("a volatile array copy");
            Address source;
            if (!address_of(conversion_node.operand(), source))
                return false;
            if (a.size_of_type(t))
                copy_object(x, source, t);
            return true;
        }
        if (n.conversion() == ConversionKind::VectorConvert)
            return vector_convert(x, t, n);
        /* a trivially copyable class copied as its bytes */
        if (n.conversion() != ConversionKind::LvalueToRvalue)
            return refuse("a conversion");
        bool is_volatile =
            node(conversion_node.operand()).type.cv().has(cv_volatile);
        if (is_vector_kind(record(t).kind) && is_volatile)
            return refuse("a volatile vector or wide object");
        if (SemanticIndex made = folded_wide(conversion_node.operand()))
            return initialize(x, t, made);
        Address from;
        if (!address_of(conversion_node.operand(), from))
            return false;
        if (is_volatile && wide(unqualified(t))) {
            volatile_copy(x, from, a.size_of_type(t));
            return true;
        }
        copy_object(x, from, t);
        return true;
    }
    case SemanticNode::Kind::VaArg: {
        Address from;
        if (!va_argument(n, from))
            return false;
        if (copy_size(t))
            copy_object(x, from, t);
        return true;
    }
    case SemanticNode::Kind::InitializerList: {
        /* [except.ctor]/3: the subobjects built are destroyed if a later
           initializer throws */
        auto mark = cleanups.size();
        uint32_t depth = ++lists;
        bool ok = initialize_list(x, t, n);
        lists--;
        forget(mark, [&](const Cleanup &c) { return c.list == depth; });
        return ok;
    }
    case SemanticNode::Kind::Call:
        return call(n, x).id != 0;
    case SemanticNode::Kind::DefaultArgument:
    case SemanticNode::Kind::DefaultMemberInitializer: {
        CallSite site(*this, n);
        size_t mark = locals.size();
        bool ok = (n.kind == SemanticNode::Kind::DefaultArgument ||
                   bind_aggregate_this(n)) &&
                  initialize(x, t, n.children()[0]);
        locals.resize(mark);
        return ok;
    }
    case SemanticNode::Kind::Comma:
        return discard(n.as<SemanticNode::Kind::Comma>().left()) &&
               initialize(x, t, n.as<SemanticNode::Kind::Comma>().right());
    case SemanticNode::Kind::StatementExpression:
        return statement_expression(n, [&] {
            /* (analysis leaves a class result an lvalue: its bytes, where
               a copy is those) */
            const Type &k = record(t);
            QualifiedType element;
            if (node(n.as<SemanticNode::Kind::StatementExpression>().result())
                        .category == ValueCategory::Prvalue ||
                k.kind != Type::Kind::ClassType ||
                !a.trivial_member(
                    a.class_of(k.entity),
                    SemanticAnalysis::ImplicitMember::CopyConstructor) ||
                a.element_destructor(t, element))
                return initialize(
                    x, t,
                    n.as<SemanticNode::Kind::StatementExpression>().result());
            Address from;
            if (!address_of(
                    n.as<SemanticNode::Kind::StatementExpression>().result(),
                    from))
                return false;
            copy_object(x, from, t);
            return true;
        });
    case SemanticNode::Kind::Conditional: {
        auto conditional_node = n.as<SemanticNode::Kind::Conditional>();
        Counted conditionally(branches);
        if (!conditional_node.when_true())
            return refuse("a conditional without a second operand");
        Label then = b->label(), otherwise = b->label(), done = b->label();
        if (!condition(conditional_node.condition(), then, otherwise))
            return false;
        b->place(then);
        if (!initialize(x, t, conditional_node.when_true()))
            return false;
        b->branch(done);
        b->place(otherwise);
        if (!initialize(x, t, conditional_node.when_false()))
            return false;
        b->place(done);
        return true;
    }
    case SemanticNode::Kind::StringLiteral:
    case SemanticNode::Kind::PredefinedName: {
        /* [dcl.init.string]/3: the literal's units, the rest zero */
        Address from;
        if (!address_of(init, from))
            return false;
        uint64_t size = a.size_of_type(t);
        uint64_t length = a.size_of_type(n.type);
        common::keep_min(length, size);
        b->copy(x.at, x.align, from.at, from.align, length);
        if (length < size)
            b->fill(b->offset(x.at, static_cast<int64_t>(length)), 1, 0,
                    size - length);
        return true;
    }
    default:
        return refuse("an object initialized from what is not built yet");
    }
}

/* [ext:clang_convertvector] each lane converted */
bool Emitter::vector_convert(const Address &x, QualifiedType t,
                             const SemanticNode &n)
{
    const SemanticIndex operand =
        n.as<SemanticNode::Kind::Conversion>().operand();
    QualifiedType source_type = node(operand).type;
    Scalar to = Scalar::I64, from = Scalar::I64;
    if (bool_vector(t) && vector(source_type) &&
        scalar_of(record(source_type).operand, from)) {
        /* [ext:clang_ext_vector_type] a bit per lane, set where nonzero */
        Address source;
        if (!materialize(operand, source))
            return false;
        Value bits = b->integer(vir::Type::I64, 0);
        for (uint64_t i = 0; i < record(t).bound; i++) {
            Value lane = load_lane(source, from, i);
            Value zero;
            if (::codegen::gen::scalar_is_float(from))
                zero = b->floating(lane.type, 0);
            else
                zero = b->integer(lane.type, 0);
            Value set = b->compare(Compare::Ne, lane, zero, false);
            Value wide_bit = b->convert(set, Scalar::I32, Scalar::U64);
            bits = b->binary(
                Binary::Or, bits,
                b->binary(Binary::Shl, wide_bit,
                          b->integer(vir::Type::I64, static_cast<int64_t>(i)),
                          false, false),
                false, false);
        }
        auto size = static_cast<uint32_t>(a.size_of_type(t));
        for (uint32_t i = 0; i < size; i++) {
            Value byte = b->binary(
                Binary::Shr, bits,
                b->integer(vir::Type::I64, static_cast<int64_t>(i * 8)), false,
                false);
            Value stored_at = b->offset(x.at, static_cast<int64_t>(i));
            Value stored = b->convert(byte, Scalar::U64, Scalar::U8);
            b->store({.address = stored_at, .scalar = Scalar::U8, .align = 1},
                     stored);
        }
        return true;
    }
    if (is_vector_kind(record(t).kind) &&
        is_vector_kind(record(source_type).kind)) {
        Wide to_w = wide_kind(record(t).operand);
        Wide from_w = wide_kind(record(source_type).operand);
        /* (a bool vector is a bit a lane: not this byte-wise store) */
        /* (nor a bool source, which load_lane reads by the byte) */
        if ((from_w == Wide::Half || from_w == Wide::Bfloat) &&
            !bool_vector(t) && !bool_vector(source_type) &&
            scalar_of(record(t).operand, to)) {
            Address source;
            if (!materialize(operand, source))
                return false;
            bool floating = ::codegen::gen::scalar_is_float(to);
            uint64_t out = ::codegen::gen::scalar_size(to);
            for (uint64_t i = 0; i < record(t).bound; i++) {
                Address lane_in = {
                    .at = b->offset(source.at, static_cast<int64_t>(i * 2)),
                    .align = align_at(source.align, i * 2)};
                Scalar target_scalar = Scalar::F32;
                if (floating)
                    target_scalar = to;
                Value v = half_to_float(from_w, lane_in, target_scalar);
                if (!v)
                    return false;
                if (!floating)
                    v = b->convert(v, Scalar::F32, to);
                b->store(
                    {.address = b->offset(x.at, static_cast<int64_t>(i * out)),
                     .scalar = to,
                     .align = align_at(x.align, i * out)},
                    v);
            }
            return true;
        }
        if ((to_w == Wide::Half || to_w == Wide::Bfloat) &&
            scalar_of(record(source_type).operand, from)) {
            Address source;
            if (!materialize(operand, source))
                return false;
            bool floating = ::codegen::gen::scalar_is_float(from);
            /* (through F32 a wide integer would round twice) */
            if (!floating && to_w == Wide::Bfloat &&
                ::codegen::gen::scalar_size(from) > 2)
                return refuse("a conversion of this vector");
            Scalar src_s = Scalar::F32;
            if (floating)
                src_s = from;
            for (uint64_t i = 0; i < record(t).bound; i++) {
                Value v = load_lane(source, from, i);
                if (!floating)
                    v = b->convert(v, from, Scalar::F32);
                Address lane_out = {
                    .at = b->offset(x.at, static_cast<int64_t>(i * 2)),
                    .align = align_at(x.align, i * 2)};
                if (!round_half(lane_out, to_w, v, src_s))
                    return false;
            }
            return true;
        }
    }
    if (!vector(t) || !vector(source_type) ||
        !scalar_of(record(t).operand, to) ||
        !scalar_of(record(source_type).operand, from))
        return refuse("a conversion of this vector");
    Address source;
    if (!materialize(operand, source))
        return false;
    uint64_t in = ::codegen::gen::scalar_size(from);
    uint64_t out = ::codegen::gen::scalar_size(to);
    uint32_t code = 0;
    if (r.target == vir::Target::X8664linux && in == 1 && out == 2 &&
        !::codegen::gen::scalar_is_signed(from) && a.size_of_type(t) == 16 &&
        x.align >= 8 && ::codegen::x64_operator_named("punpcklbw", -1, &code)) {
        Value eight = b->load({.address = source.at,
                               .scalar = Scalar::U64,
                               .align = align_at(source.align, 0)});
        /* (punpcklbw reads the low halves: the splat's) */
        Value low = b->splat(eight);
        Value zero = b->splat(b->integer(vir::Type::I64, 0));
        b->store_vector(x.at, b->x86(vir::Type::I64x2, low, zero, code),
                        x.align);
        return true;
    }
    for (uint64_t i = 0; i < a.size_of_type(t) / out; i++) {
        Value v = b->load(
            {.address = b->offset(source.at, static_cast<int64_t>(i * in)),
             .scalar = from,
             .align = align_at(source.align, i * in)});
        Value stored_at = b->offset(x.at, static_cast<int64_t>(i * out));
        Value stored = b->convert(v, from, to);
        b->store({.address = stored_at,
                  .scalar = to,
                  .align = align_at(x.align, i * out)},
                 stored);
    }
    return true;
}

/* [dcl.init.aggr]/5.1: the `this` a default member initializer of an
   aggregate's element was analysed with (n.b) is the aggregate being
   initialized */
bool Emitter::bind_aggregate_this(const SemanticNode &n)
{
    if (!aggregate_object)
        return refuse("a default member initializer with no aggregate object");
    Local self;
    self.entity = n.entity_b();
    self.place = {.address = b->slot(8, 8), .scalar = Scalar::Ptr, .align = 8};
    b->store(self.place, aggregate_object);
    locals.append(self);
    return true;
}

/* [ext:gnu_vector_size] a 16-byte vector of 4 or 2 lanes built in a register
   (zero, the listed lanes inserted) and stored whole: the lanes written one by
   one are not forwarded to the load of the vector that follows.  False when
   the lanes are of another shape (the caller writes them to memory) */
bool Emitter::vector_literal(const Address &x, QualifiedType element,
                             NodeList items, uint32_t count)
{
    Scalar lane = Scalar::I64;
    if (!scalar_of(element, lane) || lane == Scalar::Ptr ||
        ::codegen::gen::scalar_size(lane) < 4)
        return false;
    if (count > 16 / ::codegen::gen::scalar_size(lane))
        return false;
    for (uint32_t i = 0; i < count; i++) {
        Scalar given = Scalar::I64;
        if (!scalar_of(node(items[i]).type, given) || given != lane)
            return false;
    }
    vir::Type t = asm_lanes(lane);
    Value zero = b->integer(::codegen::gen::scalar_type(lane), 0);
    if (::codegen::gen::scalar_is_float(lane))
        zero = b->floating(::codegen::gen::scalar_type(lane), 0.0);
    Value v = b->splat_lanes(t, zero);
    for (uint32_t i = 0; i < count; i++) {
        Value item = value(items[i]);
        if (!item)
            return false;
        v = b->insert_lane(t, v, item, i);
    }
    b->store_vector(x.at, v, x.align);
    return true;
}

bool Emitter::initialize_list(const Address &x, QualifiedType t,
                              const SemanticNode &n)
{
    auto initializer_list_node = n.as<SemanticNode::Kind::InitializerList>();
    const Type &k = record(t);
    uint64_t size = a.size_of_type(t);
    NodeList items = a.semantics.nodes(initializer_list_node.elements_first());
    if (k.kind == Type::Kind::Array) {
        /* [dcl.init.aggr]/5: the elements without an initializer are
           value-initialized, which for these is zero */
        uint64_t element = a.size_of_type(k.operand);
        if (!element)
            return refuse("an array of an incomplete type");
        for (uint32_t i = 0; i < initializer_list_node.elements_count(); i++) {
            Address at = {
                .at = b->offset(x.at, static_cast<int64_t>(i * element)),
                .align = align_at(x.align, i * element)};
            if (!initialize(at, k.operand, items[i]))
                return false;
            built_element(k.operand, at.at);
        }
        QualifiedType destructible;
        if (initializer_list_node.elements_count() * element < size &&
            a.element_destructor(k.operand, destructible))
            return refuse("an array list shorter than its destructible array");
        if (initializer_list_node.elements_count() * element < size &&
            a.holds_data_member_pointer(k.operand))
            return refuse("a zero-initialized pointer to data member");
        if (initializer_list_node.elements_count() * element < size)
            b->fill(b->offset(x.at, static_cast<int64_t>(
                                        initializer_list_node.elements_count() *
                                        element)),
                    align_at(x.align,
                             initializer_list_node.elements_count() * element),
                    0, size - initializer_list_node.elements_count() * element);
        return true;
    }
    if (vector(t)) {
        /* [ext:gnu_vector_size] the lanes in order, the rest zero; or one
           vector, the whole value */
        if (initializer_list_node.elements_count() == 1 &&
            vector(node(items[0]).type))
            return initialize(x, t, items[0]);
        uint64_t element = a.size_of_type(k.operand);
        /* the lanes that are zero constants are the fill itself: one store
           of the whole vector (what _mm256_setzero_si256 is), not lane
           stores that the load of the vector cannot be forwarded from */
        bool all_zero = true;
        for (uint32_t i = 0; i < initializer_list_node.elements_count(); i++) {
            const SemanticNode *lane = &node(items[i]);
            /* (an int zero converted to the lane's type) */
            while (lane->kind == SemanticNode::Kind::Conversion)
                lane =
                    &node(lane->as<SemanticNode::Kind::Conversion>().operand());
            all_zero = all_zero && lane->kind == SemanticNode::Kind::Constant &&
                       lane->evaluation == Constness::Constant &&
                       !lane->as<SemanticNode::Kind::Constant>().constant();
        }
        if (all_zero || initializer_list_node.elements_count() * element < size)
            b->fill(x.at, x.align, 0, size);
        if (all_zero)
            return true;
        if (size == 16 && x.align >= 8 &&
            integer_vector(16) != vir::Type::Void &&
            vector_literal(x, k.operand, items,
                           initializer_list_node.elements_count()))
            return true;
        for (uint32_t i = 0; i < initializer_list_node.elements_count(); i++) {
            Scalar lane = Scalar::I64;
            if (!scalar_of(node(items[i]).type, lane))
                return refuse("a vector list of vectors");
            Address at = {
                .at = b->offset(x.at, static_cast<int64_t>(i * element)),
                .align = align_at(x.align, i * element)};
            if (!initialize(at, k.operand, items[i]))
                return false;
        }
        return true;
    }
    if (k.kind != Type::Kind::ClassType)
        return refuse("a list for what is not a class or array");
    const Entity &c = a.entity_table[k.entity];
    if (c.details().virtual_base_count)
        return refuse("a list of a class with virtual bases");
    /* (restored when the list is done; a failure ends the function) */
    Value enclosing = aggregate_object;
    aggregate_object = x.at;
    if (c.union_) {
        /* [dcl.init.aggr]/19: one member, the first or the designated one
           (n.a), at the start; the bytes beyond it zero, as C's */
        EntityIndex chosen;
        if (n.as<SemanticNode::Kind::InitializerList>().union_member())
            chosen = n.entity_a();
        else
            for (sema::Field m : a.members_of(c))
                if (!chosen && a.initializer_member(a.field_of(m)))
                    chosen = m;
        if (initializer_list_node.elements_count() != 1 || !chosen ||
            a.entity_table[chosen].bit_field || a.holds_data_member_pointer(t))
            return refuse("a list of a union not built yet");
        b->fill(x.at, x.align, 0, size);
        bool ok = initialize(x, a.entity_table[chosen].type, items[0]);
        aggregate_object = enclosing;
        return ok;
    }
    EntityIndex complete = list_complete;
    uint64_t at_offset = list_offset;
    list_complete = {};
    list_offset = 0;
    if (!complete) {
        complete = k.entity;
        at_offset = 0;
    }
    uint32_t i = 0;
    for (sema::Field m : a.members_of(c)) {
        const Entity &member = a.entity_table[m];
        /* [class.bit]/2: an unnamed bit-field is no member */
        if (member.bit_field && !a.initializer_member(a.field_of(m)))
            continue;
        if (i >= initializer_list_node.elements_count())
            return refuse("a list shorter than the class");
        if (member.bit_field) {
            Scalar field = Scalar::I64;
            uint64_t at_byte = member.details().offset;
            Address at = {.at = b->offset(x.at, static_cast<int64_t>(at_byte)),
                          .align = 1};
            bool is_volatile =
                t.cv().has(cv_volatile) || member.type.cv().has(cv_volatile);
            Place p;
            if (!scalar_of(member.type, field) ||
                !bit_field_place(m, at, field, is_volatile, p))
                return refuse("a bit-field of an odd shape");
            Value v = value(items[i++]);
            if (!v)
                return false;
            b->store(p, v);
            continue;
        }
        uint64_t offset = member.details().offset;
        Address at = {.at = b->offset(x.at, static_cast<int64_t>(offset)),
                      .align = align_at(x.align, offset)};
        if (member.base_subobject) {
            list_complete = complete;
            list_offset = at_offset + offset;
        }
        bool ok = initialize(at, member.type, items[i++]);
        list_complete = {};
        list_offset = 0;
        if (!ok)
            return false;
        built_element(member.type, at.at);
    }
    if (c.details().dynamic &&
        !constant_table_pointer(x, k.entity, complete, at_offset))
        return false;
    aggregate_object = enclosing;
    return true;
}

/* [basic.start.static]/2, [abi:class-types]: a constant dynamic object's
   virtual table pointer is part of its value, no constructor storing it: the
   address point, in the complete object's table, of the group at this
   subobject */
bool Emitter::constant_table_pointer(const Address &x, EntityIndex k,
                                     EntityIndex complete, uint64_t offset)
{
    Optional<const DynamicClass &> dynamic = a.dynamic_of(k);
    /* (a primary base's list stores it) */
    if (!dynamic || dynamic->primary_base)
        return true;
    Optional<const DynamicClass &> whole = a.dynamic_of(complete);
    if (!whole || a.entity_table[complete].details().virtual_base_count)
        return refuse("a constant object's virtual table pointer");
    uint32_t group = 0;
    while (group < whole->group_count &&
           a.vtable_groups[whole->first_group + group].offset != offset)
        group++;
    if (group == whole->group_count)
        return refuse("a constant object's virtual table pointer");
    int64_t point = 0;
    SymbolIndex symbol = r.unit.address_point(complete, group, &point);
    if (!symbol)
        return refuse("a virtual table not emitted");
    b->store({.address = x.at, .scalar = Scalar::Ptr, .align = 8},
             b->offset(b->symbol_address(symbol.index), point));
    return true;
}

bool Emitter::construct(const SemanticNode &n, Value object, Value vtt)
{
    auto construct_node = n.as<SemanticNode::Kind::Construct>();
    EntityIndex ctor = n.entity_b();
    const Entity &f = a.entity_table[ctor];
    /* [expr.const]/13: its object is a value, no call is made */
    if (f.immediate)
        return refuse("a construction by an immediate constructor");
    NodeList items = a.semantics.nodes(construct_node.arguments_first());
    const Type &k = record(n.type);
    if (k.kind != Type::Kind::ClassType)
        return refuse("a construction of what is not a class");
    EntityIndex klass = k.entity;
    /* [intro.object]/8: an empty class subobject may share its byte with
       another object: nothing to zero or copy */
    bool empty = a.empty_class(a.class_of(klass));
    const Type &ft = record(f.type);
    if (f.implicit && ft.parameter_count == 0) {
        /* [dcl.init]/8.2: zero-initialized first (value-initialization) */
        if (n.op && !empty) {
            if (a.holds_data_member_pointer(n.type))
                return refuse("a zero-initialized pointer to data member");
            b->fill(object, align_of(n.type), 0,
                    a.entity_table[klass].details().data_size);
        }
        /* [class.default.ctor]/3: a trivial one performs nothing, and
           clang makes no code for it */
        if (f.trivial)
            return true;
    } else if (n.op) {
        return refuse("a zero-initialization beside a user constructor");
    }
    /* [class.copy.ctor]/11: an implicit copy or move constructor of a
       trivially copyable class copies the object's bytes where it is
       called */
    if (f.implicit && ft.parameter_count == 1 &&
        construct_node.arguments_count() == 1) {
        QualifiedType p0 = a.type_table.parameters(f.type.unqualified())[0];
        const Type &pr = record(p0);
        if ((pr.kind == Type::Kind::LvalueReference ||
             pr.kind == Type::Kind::RvalueReference) &&
            record(pr.operand).kind == Type::Kind::ClassType &&
            record(pr.operand).entity == klass && f.trivial) {
            Value from = reference(items[0]);
            if (!from)
                return false;
            if (!empty)
                b->copy(object, align_of(n.type), from, align_of(n.type),
                        a.entity_table[klass].details().data_size);
            return true;
        }
    }
    /* (asked only where a call is made: asking has the constructor
       emitted) */
    /* (a base's zero-initialization would reach into the complete
       object's virtual bases) */
    if (vtt.id && n.op)
        return refuse("a zero-initialized base with virtual bases");
    SymbolIndex symbol;
    if (vtt.id)
        symbol = r.unit.base_symbol_of(ctor);
    else
        symbol = r.unit.special_symbol_of(ctor);
    if (!symbol)
        return refuse("a constructor without a symbol");
    pending_structor = true;
    call_symbol(b->symbol_address(symbol.index), f.type,
                function_cannot_throw(f), object, items, {}, vtt);
    return !*why;
}

bool Emitter::destroy(Value object, EntityIndex destructor, Value vtt)
{
    SymbolIndex symbol;
    if (vtt.id)
        symbol = r.unit.base_symbol_of(destructor);
    else
        symbol = r.unit.special_symbol_of(destructor);
    if (!symbol)
        return refuse("a destructor without a symbol");
    const Entity &f = a.entity_table[destructor];
    /* (a destructor is noexcept unless declared otherwise,
       [except.spec]/8; a subobject's that is not would need the others'
       destruction on a pad: not built yet) */
    bool non_throwing = function_cannot_throw(f);
    if (r.exceptions && !non_throwing && destroying_subobjects)
        return refuse("a destructor that may throw");
    pending_structor = true;
    call_symbol(b->symbol_address(symbol.index), f.type, non_throwing, object,
                {}, none_value, vtt);
    return !*why;
}

bool Emitter::cleanup_of(QualifiedType t, Value object, Cleanup &c) const
{
    QualifiedType element;
    EntityIndex d = a.index_of(a.element_destructor(t, element));
    if (!d)
        return false;
    c = {.object = object, .destructor = d};
    if (record(t).kind == Type::Kind::Array) {
        c.step = a.size_of_type(element);
        if (c.step)
            c.count = a.size_of_type(t) / c.step;
    }
    return true;
}

void Emitter::built_element(QualifiedType t, Value object)
{
    Cleanup c;
    if (!cleanup_of(t, object, c))
        return;
    c.eh_only = true;
    c.list = lists;
    cleanups.append(c);
}

/* the code of one cleanup */
bool Emitter::run(const Cleanup &c)
{
    if (c.handed_on)
        return true;
    if (c.stack) {
        b->stack_restore(c.object);
        return true;
    }
    if (c.abort) {
        Signature one;
        one.parameter(Scalar::Ptr);
        b->call(b->symbol_address(c.abort), one, &c.object, 1, Scalar::Ptr,
                false);
        return true;
    }
    if (c.function) {
        Signature one;
        one.parameter(Scalar::Ptr);
        if (cleanup_pad_set)
            b->unwind_to(cleanup_pad);
        cleanup_pad_set = false;
        b->call(b->symbol_address(c.function), one, &c.object, 1, Scalar::Ptr,
                false);
        b->unwind_to({});
        return true;
    }
    if (c.deallocation) {
        allocated = c.object;
        Value outer = array_count;
        array_count = c.elements;
        uint32_t first = saved_first, count = saved_count;
        saved_first = c.saved_first;
        saved_count = c.saved_count;
        bool ok = discard(c.deallocation);
        saved_first = first;
        saved_count = count;
        array_count = outer;
        return ok;
    }
    Label done;
    Place flag = {.address = c.flag, .scalar = Scalar::U8, .align = 1};
    if (c.flag) {
        Label set = b->label();
        done = b->label();
        b->branch_if(truth(b->load(flag), Scalar::U8), set, done);
        b->place(set);
        b->store(flag, b->integer(vir::Type::I32, 0));
    }
    if (!c.step) {
        if (!destroy(c.object, c.destructor, c.vtt))
            return false;
    } else {
        /* where a throwing element's destructor unwinds to; without it the
           other elements would be left */
        bool padded = cleanup_pad_set;
        Label to = cleanup_pad;
        if (r.exceptions && may_throw(c) && !padded)
            return refuse("a destructor that may throw");
        Value slot = elements_left;
        elements_left = {};
        if (!slot)
            slot = b->slot(8, 8);
        Place left = {.address = slot, .scalar = Scalar::I64, .align = 8};
        Value count = b->integer(vir::Type::I64, static_cast<int64_t>(c.count));
        if (c.built)
            count = b->load(
                {.address = c.built, .scalar = Scalar::I64, .align = 8});
        b->store(left, count);
        Label head = b->label(), body = b->label(), end = b->label();
        b->place(head);
        b->branch_if(b->compare(Compare::Ne, b->load(left),
                                b->integer(vir::Type::I64, 0), true),
                     body, end);
        b->place(body);
        Value i = b->binary(::codegen::gen::Binary::Sub, b->load(left),
                            b->integer(vir::Type::I64, 1), false, false);
        b->store(left, i);
        Value offset =
            b->binary(::codegen::gen::Binary::Mul, i,
                      b->integer(vir::Type::I64, static_cast<int64_t>(c.step)),
                      false, false);
        cleanup_pad = to;
        cleanup_pad_set = padded;
        if (!destroy(b->offset(c.object, offset), c.destructor, {}))
            return false;
        b->branch(head);
        b->place(end);
    }
    if (c.flag)
        b->place(done);
    return true;
}

bool Emitter::leave(uint32_t mark, bool pop)
{
    if (!b->is_terminated())
        for (auto i = cleanups.size(); i-- > mark;)
            if (!cleanups[i].eh_only && !exit_cleanup(i))
                return false;
    if (pop)
        cleanups.resize(mark);
    return true;
}

bool Emitter::may_throw(const Cleanup &c) const
{
    if (c.function)
        return c.function_throws;
    if (c.deallocation || !c.destructor)
        return false;
    return !function_cannot_throw(a.entity_table[c.destructor]);
}

bool Emitter::exit_cleanup(size_t i)
{
    Cleanup c = cleanups[i];
    if (!r.exceptions || !may_throw(c))
        return run(c);
    OwnedArray<Cleanup> above;
    for (size_t j = i; j < cleanups.size(); j++)
        above.append(cleanups[j]);
    cleanups.resize(i);
    for (size_t j = 1; j < above.size(); j++)
        if (above[j].extended)
            cleanups.append(above[j]);
    /* [except.ctor]/3: an array's elements before the one that threw */
    if (c.step) {
        elements_left = b->slot(8, 8);
        cleanups.append({.object = c.object,
                         .destructor = c.destructor,
                         .step = c.step,
                         .built = elements_left});
    }
    Label pad;
    bool ok = unwind_pad(pad);
    cleanups.resize(i);
    for (const Cleanup &x : above)
        cleanups.append(x);
    if (!ok)
        return refuse("a landing pad for the call of a cleanup here");
    cleanup_pad = pad;
    cleanup_pad_set = true;
    ok = run(c);
    cleanup_pad_set = false;
    return ok;
}

/* whether no exception from inside try i leaves the function: a handler
   catch (...) there or around it, or the function is non-throwing */
bool Emitter::stays_inside(size_t i) const
{
    if (!filtered() && function_cannot_throw(a.entity_table[r.function]))
        return true;
    for (size_t j = 0; j <= i; j++) {
        const SemanticNode &n = *tries[j].handlers;
        NodeList items = a.semantics.nodes(
            n.as<SemanticNode::Kind::TryStatement>().handlers_first());
        for (uint32_t k = 0;
             k < n.as<SemanticNode::Kind::TryStatement>().handlers_count(); k++)
            if (node(items[k]).as<SemanticNode::Kind::Handler>().caught() ==
                QualifiedType())
                return true;
    }
    return false;
}

/* (as the C lowering's definition_body) */
bool has_filter(const Entity &x)
{
    return x.exceptions.allows == ExceptionSpecification::Allowance::Types ||
           x.exceptions.unexpected_on_violation;
}

bool Emitter::filtered() const
{
    return r.exceptions && has_filter(a.entity_table[r.function]);
}

/* whether pad p runs the cleanups there are from mark on */
bool Emitter::pad_runs(const Pad &p, uint32_t mark) const
{
    if (p.count != cleanups.size() - mark)
        return false;
    for (uint32_t i = 0; i < p.count; i++) {
        const Cleanup &x = pad_cleanups[p.first + i];
        const Cleanup &y = cleanups[mark + i];
        if (x.object.id != y.object.id || x.destructor != y.destructor ||
            x.deallocation != y.deallocation || x.abort != y.abort ||
            x.saved_first != y.saved_first || x.function != y.function ||
            x.count != y.count || x.built.id != y.built.id ||
            x.flag.id != y.flag.id || x.handed_on != y.handed_on)
            return false;
    }
    return true;
}

bool Emitter::unwind_pad(Label &pad)
{
    store_homes();
    /* [except.terminate] an exception leaving an inlined noexcept function
       ends the program: from a call of its body that no try block of the
       body is around, the pad is the terminate pad */
    for (size_t k = inlined.size(); k-- > 0;) {
        if (!function_cannot_throw(a.entity_table[inlined[k].function]))
            continue;
        if (tries.size() > inlined[k].tries)
            break;
        uint32_t personality = 0;
        if (!r.unit.eh_symbols(&personality, &begin_catch_symbol,
                               &terminate_symbol, &end_catch_symbol,
                               &rethrow_symbol))
            return false;
        b->personality(personality);
        if (!terminate_pad.id)
            terminate_pad = b->label();
        pad = terminate_pad;
        return true;
    }
    /* the innermost try block this point is in (a return's cleanups of
       what was made before a try are outside it) */
    for (size_t i = tries.size(); i-- > 0;) {
        const TryScope &t = tries[i];
        if (cleanups.size() < t.mark)
            continue;
        if (allocations || partial)
            return false;
        /* a constructor's or destructor's subobjects are not destroyed by
           a pad yet: no exception from here may leave the body */
        if ((constructed_members || (has_epilogue && !epilogue_cleaned)) &&
            !stays_inside(i))
            return false;
        for (const Inlined &x : inlined)
            if (function_cannot_throw(a.entity_table[x.function]))
                return false;
        uint32_t personality = 0;
        if (!r.unit.eh_symbols(&personality, &begin_catch_symbol,
                               &terminate_symbol, &end_catch_symbol,
                               &rethrow_symbol))
            return false;
        b->personality(personality);
        /* (a pad for each call would be too many for a long block) */
        if (try_pads.size() > t.first_pad && try_pads.back().scope == i &&
            pad_runs(try_pads.back(), t.mark)) {
            pad = try_pads.back().label;
            return true;
        }
        Pad made = {.label = b->label(),
                    .first = pad_cleanups.size(),
                    .count = cleanups.size() - t.mark,
                    .scope = static_cast<uint32_t>(i)};
        for (size_t j = t.mark; j < cleanups.size(); j++)
            pad_cleanups.append(cleanups[j]);
        try_pads.append(made);
        pad = made.label;
        return true;
    }
    bool cannot_throw =
        !filtered() && function_cannot_throw(a.entity_table[r.function]);
    if (!cannot_throw) {
        /* [except.terminate] the exception may not leave an inlined
           noexcept function: no terminate scope inside a function that can
           throw yet */
        for (const Inlined &x : inlined)
            if (function_cannot_throw(a.entity_table[x.function]))
                return false;
        /* a constructor's, placement new-expression's and some arrays'
           partial destruction: not built yet */
        if (constructed_members || allocations ||
            (has_epilogue && !epilogue_cleaned) || partial)
            return false;
        if (!filtered() &&
            std::all_of(cleanups.begin(), cleanups.end(),
                        [](const Cleanup &c) { return c.stack; }))
            return true;
    }
    uint32_t personality = 0;
    if (!r.unit.eh_symbols(&personality, &begin_catch_symbol, &terminate_symbol,
                           &end_catch_symbol, &rethrow_symbol))
        return false;
    b->personality(personality);
    if (filtered() && !unexpected_symbol &&
        !r.unit.filter_symbols(r.function, filter_types.data(),
                               static_cast<uint32_t>(filter_types.size()),
                               &filter_count, &unexpected_symbol))
        return false;
    if (cannot_throw) {
        if (!terminate_pad.id)
            terminate_pad = b->label();
        pad = terminate_pad;
        return true;
    }
    auto count = cleanups.size();
    if (!pads.empty() && pad_runs(pads.back(), 0)) {
        pad = pads.back().label;
        return true;
    }
    Pad made = {
        .label = b->label(), .first = pad_cleanups.size(), .count = count};
    for (const Cleanup &c : cleanups)
        pad_cleanups.append(c);
    pads.append(made);
    pad = made.label;
    return true;
}

void Emitter::store_home(Value v)
{
    if (!homeable(v) || b->is_constant(v))
        return;
    Value slot;
    for (const Home &h : homes)
        if (h.id == v.id)
            slot = h.slot;
    if (!slot.id) {
        slot = b->slot(8, 8);
        homes.append({.id = v.id, .slot = slot});
    }
    b->store({.address = slot, .scalar = home_scalar(v.type), .align = 8}, v);
}

void Emitter::store_homes()
{
    for (const Cleanup &c : cleanups) {
        store_home(c.object);
        store_home(c.vtt);
        store_home(c.elements);
        store_home(c.built);
        store_home(c.flag);
    }
}

Value Emitter::pad_value(Value v)
{
    if (!homeable(v) || b->is_constant(v))
        return v;
    for (const Home &h : homes)
        if (h.id == v.id)
            return b->load(
                {.address = h.slot, .scalar = home_scalar(v.type), .align = 8});
    return v;
}

void Emitter::clear_pad_flag(Value normal)
{
    if (!normal)
        return;
    for (const PadFlag &f : pad_flags)
        if (f.normal == normal.id)
            b->store({.address = f.pad, .scalar = Scalar::U8, .align = 1},
                     b->integer(vir::Type::I32, 0));
}

bool Emitter::run_pad_cleanups(const Pad &p, bool handled)
{
    /* a pad's cleanups may be built after their blocks, whose objects live
       until they run ([except.ctor]): its temporaries share no storage */
    ScopedValue<bool> unshared(pad_storage, true);
    for (uint32_t i = p.count; i-- > 0;) {
        Cleanup c = pad_cleanups[p.first + i];
        for (const PadFlag &f : pad_flags)
            if (c.flag.id && f.normal == c.flag.id)
                c.flag = f.pad;
        c.object = pad_value(c.object);
        c.vtt = pad_value(c.vtt);
        c.elements = pad_value(c.elements);
        c.built = pad_value(c.built);
        c.flag = pad_value(c.flag);
        if (c.stack && !handled)
            continue;
        /* [except.throw]/7: a second exception on the way ends the
           program */
        if (may_throw(c)) {
            if (!terminate_pad.id)
                terminate_pad = b->label();
            cleanup_pad = terminate_pad;
            cleanup_pad_set = true;
        }
        bool ok = run(c);
        cleanup_pad_set = false;
        if (!ok)
            return false;
    }
    return true;
}

void Emitter::begin_try(const SemanticNode &handlers)
{
    tries.append({.mark = cleanups.size(),
                  .first_pad = try_pads.size(),
                  .handlers = handlers,
                  .dispatch = b->label(),
                  .exception = {.address = b->slot(8, 8),
                                .scalar = Scalar::Ptr,
                                .align = 8},
                  .selector = {.address = b->slot(4, 4),
                               .scalar = Scalar::I32,
                               .align = 4}});
}

bool Emitter::catch_clauses(size_t innermost, OwnedArray<uint32_t> &clauses)
{
    for (size_t i = innermost + 1; i-- > 0;) {
        const SemanticNode &n = *tries[i].handlers;
        NodeList items = a.semantics.nodes(
            n.as<SemanticNode::Kind::TryStatement>().handlers_first());
        for (uint32_t k = 0;
             k < n.as<SemanticNode::Kind::TryStatement>().handlers_count();
             k++) {
            const SemanticNode &h = node(items[k]);
            SymbolIndex type;
            if (h.as<SemanticNode::Kind::Handler>().caught() !=
                QualifiedType()) {
                type = r.unit.typeinfo_symbol(
                    h.as<SemanticNode::Kind::Handler>().caught().unqualified(),
                    h.at);
                if (!type)
                    return refuse("a handler's std::type_info object");
            }
            clauses.append(type.index);
            if (!type)
                return true;
        }
    }
    /* (no handler takes every exception: one that leaves would need the
       exception specification's filter in these pads) */
    if (filtered())
        return refuse("typed handlers under a dynamic exception "
                      "specification");
    /* [except.spec]/5: nothing leaves a non-throwing function */
    if (function_cannot_throw(a.entity_table[r.function]))
        clauses.append(0);
    return true;
}

bool Emitter::rethrow()
{
    ThrowSymbols symbols;
    Label pad;
    if (!r.exceptions || !r.unit.throw_symbols(none_value, &symbols) ||
        !unwind_pad(pad))
        return refuse("a rethrow where an exception needs a landing pad");
    Signature none;
    b->unwind_to(pad);
    b->call(b->symbol_address(symbols.rethrow), none, Scalar::Ptr, false);
    b->unwind_to({});
    b->trap();
    return true;
}

bool Emitter::throw_expression(const SemanticNode &n)
{
    auto throw_exception_node = n.as<SemanticNode::Kind::ThrowException>();
    if (!throw_exception_node.initialization())
        return rethrow();
    ThrowSymbols symbols;
    if (!r.exceptions || !r.unit.throw_symbols(n, &symbols))
        return refuse("a throw-expression's runtime symbols");
    Signature allocate;
    allocate.parameter(Scalar::U64);
    allocate.result(Scalar::Ptr);
    Value size = b->integer(
        vir::Type::I64,
        static_cast<int64_t>(a.size_of_type(throw_exception_node.thrown())));
    Value object = b->call(b->symbol_address(symbols.allocate), allocate, &size,
                           1, Scalar::Ptr, true);
    /* an exception from the initialization frees the exception object */
    auto mark = cleanups.size();
    cleanups.append(
        {.object = object, .destructor = {}, .function = symbols.free});
    /* a constructor's call names the object (the tree's Allocated) */
    Value outer = allocated;
    allocated = object;
    const SemanticNode &x = node(throw_exception_node.initialization());
    bool made = false;
    if (x.kind == SemanticNode::Kind::Construct &&
        x.as<SemanticNode::Kind::Construct>().object())
        made = discard(throw_exception_node.initialization());
    else
        made = initialize({.at = object, .align = 16},
                          throw_exception_node.thrown(),
                          throw_exception_node.initialization());
    allocated = outer;
    if (!made)
        return false;
    uint32_t free = symbols.free;
    forget(mark, [free](const Cleanup &c) { return c.function == free; });
    Label pad;
    if (!unwind_pad(pad))
        return refuse("a throw where an exception needs a landing pad");
    Signature thrown;
    for (int i = 0; i < 3; i++)
        thrown.parameter(Scalar::Ptr);
    Value destructor = b->integer(vir::Type::Ptr, 0);
    if (symbols.destructor)
        destructor = b->symbol_address(symbols.destructor);
    const std::array<Value, 3> arguments = {
        object, b->symbol_address(symbols.type), destructor};
    b->unwind_to(pad);
    b->call(b->symbol_address(symbols.thrown), thrown, arguments.data(), 3,
            Scalar::Ptr, false);
    b->unwind_to({});
    b->trap();
    return true;
}

bool Emitter::handler(const SemanticNode &h, Value exception, bool rethrown)
{
    auto handler_node = h.as<SemanticNode::Kind::Handler>();
    Signature begin;
    begin.parameter(Scalar::Ptr);
    begin.result(Scalar::Ptr);
    Value outer = caught;
    caught = b->call(b->symbol_address(begin_catch_symbol), begin, &exception,
                     1, Scalar::Ptr, true);
    /* __cxa_end_catch when the handler is left, by any way (it ignores the
       argument a cleanup function is given) */
    auto mark = cleanups.size();
    cleanups.append({.object = b->integer(vir::Type::Ptr, 0),
                     .destructor = {},
                     .function = end_catch_symbol});
    bool ok = (!handler_node.declaration() ||
               statement(handler_node.declaration())) &&
              statement(handler_node.block());
    if (ok && rethrown && !b->is_terminated())
        ok = rethrow();
    caught = outer;
    return ok && leave(mark, true);
}

void Emitter::keep_handler_typeinfo(const SemanticNode &handlers)
{
    auto statement_node = handlers.as<SemanticNode::Kind::TryStatement>();
    NodeList items = a.semantics.nodes(statement_node.handlers_first());
    for (uint32_t k = 0; k < statement_node.handlers_count(); k++) {
        const SemanticNode &h = node(items[k]);
        if (h.as<SemanticNode::Kind::Handler>().caught() == QualifiedType())
            continue;
        if (SymbolIndex type = r.unit.typeinfo_symbol(
                h.as<SemanticNode::Kind::Handler>().caught().unqualified(),
                h.at))
            r.unit.keep_symbol(type);
    }
}

bool Emitter::end_try(const SemanticNode &handlers, bool rethrown)
{
    auto try_statement_node = handlers.as<SemanticNode::Kind::TryStatement>();
    TryScope t = tries.back();
    /* nothing may throw into the handlers: they have no code */
    if (try_pads.size() == t.first_pad && !t.reached) {
        /* [impl.clang] their std::type_info objects are emitted all the
           same */
        if (r.unit.has_rtti() && a.entity_table[r.function].linkage_of_name ==
                                     Entity::Linkage::External)
            keep_handler_typeinfo(handlers);
        tries.resize(tries.size() - 1);
        return true;
    }
    Label done = b->label();
    if (!b->is_terminated())
        b->branch(done);
    for (size_t i = t.first_pad; i < try_pads.size(); i++) {
        const Pad p = try_pads[i];
        OwnedArray<uint32_t> clauses;
        if (!catch_clauses(p.scope, clauses))
            return false;
        Value selector;
        Value exception =
            b->landing_pad(p.label, clauses.data(), clauses.size(),
                           p.count || t.mark, selector);
        if (!run_pad_cleanups(p, true))
            return false;
        b->store(t.exception, exception);
        b->store(t.selector, selector);
        b->branch(t.dispatch);
    }
    try_pads.resize(t.first_pad);
    tries.resize(tries.size() - 1);
    /* what the try made is destroyed by now (a constructor's members,
       whose cleanups are still listed) */
    cleanups.resize(t.mark);
    b->place(t.dispatch);
    NodeList items = a.semantics.nodes(try_statement_node.handlers_first());
    bool all = false;
    for (uint32_t k = 0; k < try_statement_node.handlers_count() && !all; k++) {
        const SemanticNode &h = node(items[k]);
        Label next;
        if (h.as<SemanticNode::Kind::Handler>().caught() == QualifiedType()) {
            all = true;
        } else {
            SymbolIndex type = r.unit.typeinfo_symbol(
                h.as<SemanticNode::Kind::Handler>().caught().unqualified(),
                h.at);
            Label match = b->label();
            next = b->label();
            b->branch_if(b->selects(b->load(t.selector), type.index), match,
                         next);
            b->place(match);
        }
        if (!handler(h, b->load(t.exception), rethrown))
            return false;
        if (!b->is_terminated())
            b->branch(done);
        if (!all)
            b->place(next);
    }
    if (!all) {
        /* on to the try around this one, or out of the function */
        uint32_t outer_mark = 0;
        if (!tries.empty())
            outer_mark = tries.back().mark;
        Pad between = {.label = {},
                       .first = pad_cleanups.size(),
                       .count = t.mark - outer_mark};
        for (uint32_t i = outer_mark; i < t.mark; i++)
            pad_cleanups.append(cleanups[i]);
        Value exception = b->load(t.exception);
        if (!run_pad_cleanups(between, !tries.empty()))
            return false;
        if (!tries.empty()) {
            TryScope &outer = tries.back();
            outer.reached = true;
            b->store(outer.exception, exception);
            b->store(outer.selector, b->load(t.selector));
            b->branch(outer.dispatch);
        } else if (function_cannot_throw(a.entity_table[r.function])) {
            Signature one, none;
            one.parameter(Scalar::Ptr);
            b->call(b->symbol_address(begin_catch_symbol), one, &exception, 1,
                    Scalar::Ptr, false);
            b->call(b->symbol_address(terminate_symbol), none, Scalar::Ptr,
                    false);
            b->trap();
        } else {
            b->resume(exception);
        }
    }
    b->place(done);
    return true;
}

bool Emitter::emit_pads()
{
    for (const Pad &p : pads) {
        Value exception, selector;
        if (filtered())
            exception = b->filter_pad(p.label, filter_types.data(),
                                      filter_count, &selector);
        else
            exception = b->landing_pad(p.label, false);
        /* (a named return object is destroyed here alone, so a destructor
           that may throw is first refused here) */
        if (!run_pad_cleanups(p, false))
            return false;
        if (selector.id) {
            /* (a filter's selector is negative) */
            Label refused_type = b->label(), onward = b->label();
            b->branch_if(b->compare(Compare::Lt, selector,
                                    b->integer(vir::Type::I32, 0), true),
                         refused_type, onward);
            b->place(refused_type);
            Signature one;
            one.parameter(Scalar::Ptr);
            b->call(b->symbol_address(unexpected_symbol), one, &exception, 1,
                    Scalar::Ptr, false);
            b->trap();
            b->place(onward);
        }
        b->resume(exception);
    }
    if (!terminate_pad.id)
        return true;
    Value exception = b->landing_pad(terminate_pad, true);
    Signature one, none;
    one.parameter(Scalar::Ptr);
    b->call(b->symbol_address(begin_catch_symbol), one, &exception, 1,
            Scalar::Ptr, false);
    b->call(b->symbol_address(terminate_symbol), none, Scalar::Ptr, false);
    b->trap();
    return true;
}

Value Emitter::call_symbol(Value callee, QualifiedType function_type,
                           bool non_throwing, Value object, NodeList items,
                           Optional<const Address &> into, Value vtt)
{
    auto mark = cleanups.size();
    /* (an argument's temporaries are the full-expression's) */
    bool outer_extend = extend_arrays;
    extend_arrays = false;
    Signature signature;
    Argument result;
    bool returns = false;
    /* the object evaluated after the arguments (taken before they are:
       theirs are calls of their own) */
    SemanticIndex after = late_object;
    late_object = {};
    int64_t slot_after = late_slot;
    late_slot = -1;
    bool tail = pending_tail;
    pending_tail = false;
    if (tail && instrumented)
        return refused("a musttail call under -finstrument-functions");
    if (tail)
        tails++;
    bool reversed = right_first;
    right_first = false;
    bool returns_this = pending_structor && structors_return_this();
    pending_structor = false;
    bool with_this = object.id != 0 || after;
    OwnedArray<Argument> parameters;
    if (!signature_of(function_type, with_this, signature, result, returns,
                      parameters, vtt.id != 0))
        return refused(signature_reason);
    bool variadic = record(function_type).variadic;
    if (items.size() < parameters.size() ||
        (items.size() > parameters.size() && !variadic))
        return refused("default arguments");
    Address destination;
    bool aggregate = returns && result.aggregate;
    if (aggregate) {
        if (into)
            destination = *into;
        else if (!can_destroy_temporary(result.type))
            return refused("a discarded result with a destructor");
        else
            destination = temporary_object(result.type);
    }
    if (tail && !tail_possible(function_type, result, returns, parameters,
                               non_throwing, items, with_this, vtt.id != 0))
        return {};
    OwnedArray<Value> arguments;
    /* SPEC-vir.md 9.2: the sret pointer first */
    if (aggregate && result.passing.kind == Passing::Kind::Result)
        arguments.append(destination.at);
    size_t object_at = arguments.size();
    if (with_this)
        arguments.append(object);
    if (vtt.id)
        arguments.append(vtt);
    /* the right operand of an assignment written with an operator first
       ([expr.ass]/1): its values held until the left's are appended */
    if (reversed) {
        if (items.size() != 2 || parameters.size() != 2)
            return refused("an assignment operator of other than two "
                           "operands");
        OwnedArray<Value> right;
        if (!argument(parameters[1], items[1], right) ||
            !argument(parameters[0], items[0], arguments))
            return {};
        for (Value v : right)
            arguments.append(v);
    }
    for (uint32_t i = 0; !reversed && i < items.size(); i++) {
        if (i >= parameters.size()) {
            /* [expr.call]/12: through the ellipsis, already promoted */
            Scalar s = Scalar::I64;
            if (!scalar_of(node(items[i]).type, s)) {
                Argument x;
                if (!argument_of(node(items[i]).type, false, x) ||
                    !x.aggregate || x.indirect)
                    return refused("a variadic argument that is not a scalar");
                if (!class_argument(x, items[i], arguments))
                    return {};
                signature.parameter(x.passing, true);
                continue;
            }
            Value v = value(items[i]);
            if (!v)
                return {};
            signature.parameter(s, true);
            arguments.append(b->to_piece(v, s));
            continue;
        }
        if (!argument(parameters[i], items[i], arguments))
            return {};
    }
    if (after) {
        object = value(after);
        if (!object)
            return {};
        arguments[object_at] = object;
        if (slot_after >= 0)
            callee = virtual_callee(object, slot_after);
    }
    if (tail && r.windows) {
        /* [ext:clang_musttail] the arguments by the address of a copy are
           copied (all made already) to the caller's own incoming copies,
           which the callee is given; the prototypes are the same */
        uint32_t first = 0;
        if (with_this)
            first++;
        if (vtt.id)
            first++;
        for (uint32_t i = 0; i < parameters.size(); i++) {
            const Argument &p = parameters[i];
            if (!p.aggregate || p.indirect ||
                p.passing.kind != Passing::Kind::Memory)
                continue;
            if (first + i >= memory_parameters.size() ||
                !memory_parameters[first + i].id)
                return refused("a musttail call to a function of another "
                               "prototype");
            Address to = {.at = memory_parameters[first + i],
                          .align = align_of(p.type)};
            Address from = {.at = arguments[object_at + first + i],
                            .align = align_of(p.type)};
            if (to.at.id != from.at.id)
                copy_object(to, from, p.type);
            arguments[object_at + first + i] = to.at;
        }
    }
    /* the callee owns the arguments it destroys from here on; the pad has
       the temporaries the arguments made ([except.ctor]/3) */
    forget(mark, [](const Cleanup &c) { return c.argument; });
    extend_arrays = outer_extend;
    Label pad;
    if (tail) {
        /* the frame is gone when the callee runs: nothing may be left to
           destroy, here or in a pad */
        if (!cleanups.empty() || has_epilogue || !tries.empty())
            return refused("a musttail return with objects to destroy");
        b->musttail_next();
    } else if (cleanup_pad_set) {
        pad = cleanup_pad;
        cleanup_pad_set = false;
    } else if (r.exceptions && !non_throwing && !unwind_pad(pad)) {
        return refused("a call that may throw where an exception needs a "
                       "landing pad");
    }
    /* (set around this call only: the arguments' calls chose their own) */
    b->unwind_to(pad);
    if (returns_this) {
        /* declared as the callee has it (the inliner's match), not used */
        signature.result(Scalar::Ptr);
        b->call(callee, signature, arguments.data(), arguments.size(),
                Scalar::Ptr, true);
        b->unwind_to({});
        return {};
    }
    if (!aggregate) {
        Value v = b->call(callee, signature, arguments.data(), arguments.size(),
                          result.scalar, returns);
        b->unwind_to({});
        if (!returns)
            return {};
        return v;
    }
    std::array<Value, 4> pieces;
    b->call(callee, signature, arguments.data(), arguments.size(),
            &result.passing, pieces.data());
    b->unwind_to({});
    if (result.passing.kind == Passing::Kind::Registers) {
        b->store_pieces(result.passing, destination.at, destination.align,
                        pieces.data());
    }
    if (!into)
        temporary_made(result.type, destination.at);
    return destination.at;
}

bool Emitter::argument(const Argument &p, SemanticIndex item,
                       OwnedArray<Value> &out)
{
    if (p.aggregate)
        return class_argument(p, item, out);
    QualifiedType to;
    Value v;
    if (referee_of(p.type, to))
        v = reference(item);
    else
        v = value(item);
    if (!v)
        return false;
    out.append(b->to_piece(v, p.scalar));
    return true;
}

/* whether none of the arguments goes on the stack (AAPCS64's x0-x7 and
   v0-v7, System V's six and eight), counted on the safe side */
bool Emitter::arguments_in_registers(const OwnedArray<Argument> &parameters,
                                     bool with_this, bool vtt) const
{
    uint32_t general = 0, vector = 0;
    if (with_this)
        general++;
    if (vtt)
        general++;
    for (const Argument &p : parameters) {
        if (p.aggregate) {
            /* (a 16-byte aligned one may skip a register) */
            if (p.passing.align > 8)
                general++;
            for (uint32_t i = 0; i < p.passing.pieces; i++) {
                if (p.passing.classes[i] == vir::VirClassInt)
                    general++;
                else
                    vector++;
            }
        } else if (::codegen::gen::scalar_is_float(p.scalar)) {
            vector++;
        } else {
            general++;
        }
    }
    uint32_t limit = 8;
    if (r.target == vir::Target::X8664linux)
        limit = 6;
    return general <= limit && vector <= 8;
}

/* [ext:clang_musttail]: the cases the targets' tail jumps cover without
   anything of this frame reaching the callee */
bool Emitter::tail_possible(QualifiedType function_type, const Argument &result,
                            bool returns,
                            const OwnedArray<Argument> &parameters,
                            bool non_throwing, NodeList items, bool with_this,
                            bool vtt)
{
    const Entity &own = a.entity_table[r.function];
    if (r.exceptions && !non_throwing && function_cannot_throw(own))
        return refuse("a musttail call that needs a terminate pad");
    /* (Windows x64: the stack arguments go to the caller's own words, and a
       parameter by the address of a copy to the caller's own copy) */
    if (record(function_type).variadic ||
        (!r.windows && r.target != vir::Target::X8664linux &&
         !arguments_in_registers(parameters, with_this, vtt)))
        return refuse("a musttail call with arguments on the stack");
    if (returns && result.aggregate &&
        result.passing.kind != Passing::Kind::Registers)
        return refuse("a musttail call with a result in memory");
    for (uint32_t i = 0; i < parameters.size(); i++) {
        const Argument &p = parameters[i];
        bool own_copy =
            r.windows && !p.indirect && p.passing.kind == Passing::Kind::Memory;
        if (p.aggregate && !own_copy &&
            (p.indirect || p.passing.kind != Passing::Kind::Registers))
            return refuse("a musttail call with a class argument in memory");
        QualifiedType to;
        if (!p.aggregate && referee_of(p.type, to) &&
            node(items[i]).category == ValueCategory::Prvalue)
            return refuse("a musttail call with a temporary argument");
    }
    return true;
}

bool Emitter::class_argument(const Argument &p, SemanticIndex item,
                             OwnedArray<Value> &out)
{
    /* an lvalue's bytes read where they are (a copy of a trivially
       copyable class, [class.copy.ctor]/14) into registers; in memory the
       callee owns the object it is given, so the bytes go to a temporary */
    const SemanticNode &n = node(item);
    Address x;
    Optional<const Saved &> kept = saved_node(item);
    if (kept && kept->address.at && !a.destroyed_by_callee(p.type)) {
        /* a placement argument made once ([expr.new]/28): that object */
        x = kept->address;
    } else if (n.kind == SemanticNode::Kind::Entity && n.op) {
        /* a parameter handed on (an inheriting constructor's, a closure's
           __invoke's): the object the caller made, no copy */
        QualifiedType element;
        bool relocated = a.destroyed_by_callee(p.type);
        if (!p.indirect && !relocated && a.element_destructor(p.type, element))
            return refuse("an argument temporary with a destructor");
        if (!address_of(item, x))
            return false;
        /* ([[clang::trivial_abi]]: handed on by its bytes, and the callee
           alone destroys it, as clang's) */
        for (Cleanup &c : cleanups)
            if (relocated && c.object.id == x.at.id)
                c.handed_on = true;
        /* (a half's piece is 4 bytes: only from a temporary's whole word) */
    } else if (!p.indirect && p.passing.kind == Passing::Kind::Registers &&
               p.passing.size != 2 &&
               n.kind == SemanticNode::Kind::Conversion &&
               n.conversion() == ConversionKind::LvalueToRvalue &&
               !node(n.as<SemanticNode::Kind::Conversion>().operand())
                    .type.cv()
                    .has(cv_volatile) &&
               !folded_wide(n.as<SemanticNode::Kind::Conversion>().operand())) {
        if (!address_of(n.as<SemanticNode::Kind::Conversion>().operand(), x))
            return false;
    } else {
        /* ([[clang::trivial_abi]]: the callee destroys it, the caller only
           if an exception leaves before the call) */
        bool callee = a.destroyed_by_callee(p.type);
        if (!callee && !can_destroy_temporary(p.type))
            return refuse("an argument temporary with a destructor");
        x = temporary_object(p.type);
        if (!initialize(x, p.type, item))
            return false;
        Cleanup c;
        if (!callee) {
            temporary_made(p.type, x.at);
        } else if (cleanup_of(p.type, x.at, c)) {
            c.eh_only = true;
            c.argument = true;
            cleanups.append(c);
        }
    }
    if (p.indirect || p.passing.kind != Passing::Kind::Registers) {
        out.append(x.at);
        return true;
    }
    std::array<Value, 4> pieces;
    b->load_pieces(p.passing, x.at, x.align, pieces.data());
    for (uint32_t i = 0; i < p.passing.pieces; i++)
        out.append(pieces[i]);
    return true;
}

bool Emitter::can_destroy_temporary(QualifiedType t) const
{
    QualifiedType element;
    return !a.element_destructor(t, element) || full_expression;
}

void Emitter::temporary_made(QualifiedType t, Value object)
{
    Cleanup c;
    if (!cleanup_of(t, object, c))
        return;
    /* [expr.log.and], [expr.cond]: made on this path alone */
    if (branches) {
        if (!clears_flags)
            needs_flags = true;
        c.flag = b->slot(1, 1);
        temporary_flags.append(c.flag);
        b->store({.address = c.flag, .scalar = Scalar::U8, .align = 1},
                 b->integer(vir::Type::I32, 1));
    }
    cleanups.append(c);
}

SemanticIndex Emitter::bound_temporary(SemanticIndex index) const
{
    bool through_base = false;
    for (;;) {
        const SemanticNode &root = node(index);
        /* [expr.ref]/6.2: a member of a class prvalue, or of such one */
        if (root.kind == SemanticNode::Kind::Member &&
            (node(root.as<SemanticNode::Kind::Member>().object()).category ==
                 ValueCategory::Prvalue ||
             node(root.as<SemanticNode::Kind::Member>().object()).kind ==
                 SemanticNode::Kind::Member)) {
            index = root.as<SemanticNode::Kind::Member>().object();
            continue;
        }
        if (root.kind != SemanticNode::Kind::Indirection)
            return index;
        const SemanticNode &operand =
            node(root.as<SemanticNode::Kind::Indirection>().operand());
        /* a base class subobject, *(Base *)&temporary */
        if (operand.kind == SemanticNode::Kind::Conversion &&
            operand.conversion() == ConversionKind::DerivedToBase &&
            node(operand.as<SemanticNode::Kind::Conversion>().operand()).kind ==
                SemanticNode::Kind::Address) {
            index = node(operand.as<SemanticNode::Kind::Conversion>().operand())
                        .as<SemanticNode::Kind::Address>()
                        .operand();
            through_base = true;
            continue;
        }
        /* [class.temporary]/6.6: a cast to a reference, *&prvalue */
        if (operand.kind == SemanticNode::Kind::Address &&
            operand.as<SemanticNode::Kind::Address>().operand()) {
            if (node(operand.as<SemanticNode::Kind::Address>().operand())
                    .category == ValueCategory::Prvalue)
                return operand.as<SemanticNode::Kind::Address>().operand();
            if (node(operand.as<SemanticNode::Kind::Address>().operand())
                    .kind == SemanticNode::Kind::Indirection) {
                index = operand.as<SemanticNode::Kind::Address>().operand();
                continue;
            }
        }
        if (operand.category == ValueCategory::Prvalue &&
            (through_base || in_memory(operand.type)) &&
            record(operand.type).kind == Type::Kind::ClassType)
            return root.as<SemanticNode::Kind::Indirection>().operand();
        return index;
    }
}

bool Emitter::materialize(SemanticIndex index, Address &x)
{
    const SemanticNode &n = node(index);
    bool extended = take_extended(index);
    if (!extended && !can_destroy_temporary(n.type))
        return refuse("a temporary with a destructor");
    x = temporary_object(n.type);
    if (!initialize(x, n.type, index))
        return false;
    auto mark = cleanups.size();
    temporary_made(n.type, x.at);
    if (extended && cleanups.size() > mark)
        cleanups.back().extended = true;
    return true;
}

Value Emitter::reference(SemanticIndex index)
{
    const SemanticNode &n = node(index);
    /* [dcl.fct.default]/5: bound at the call, whose builtins it reads */
    if (n.kind == SemanticNode::Kind::DefaultArgument) {
        CallSite site(*this, n);
        return reference(
            n.as<SemanticNode::Kind::DefaultArgument>().initializer());
    }
    SemanticIndex bound = index;
    if (n.kind == SemanticNode::Kind::BindReference)
        bound = n.as<SemanticNode::Kind::BindReference>().operand();
    const SemanticNode &o = node(bound);
    if (o.category != ValueCategory::Prvalue) {
        Address x;
        if (!address_of(bound, x))
            return {};
        return x.at;
    }
    for (SemanticIndex i : static_bindings)
        if (i == index)
            return static_bound(bound);
    /* [dcl.init.ref]/5.3: a temporary materialized from the prvalue; its
       lifetime is the reference's ([class.temporary]/6), the function's
       for a slot */
    Scalar s = Scalar::I64;
    if (in_memory(o.type) || record(o.type).kind == Type::Kind::Array) {
        Address x;
        if (!materialize(bound, x))
            return {};
        return x.at;
    }
    if (!scalar_of(o.type, s))
        return refused("a reference bound to a prvalue of this type");
    Value v = value(bound);
    if (!v)
        return {};
    uint32_t size = ::codegen::gen::scalar_size(s);
    Place slot = {.address = b->slot(size, size), .scalar = s, .align = size};
    b->store(slot, v);
    return slot.address;
}

Value Emitter::constant(Scalar s, uint64_t value)
{
    if (s == Scalar::Ptr)
        return b->integer(vir::Type::Ptr, 0);
    if (s == Scalar::F32 || s == Scalar::F64) {
        double d = floating_value(value);
        if (d != d) {
            /* (the bits, which a conversion of the number would quiet) */
            if (s == Scalar::F64)
                return b->bitcast(
                    b->integer(vir::Type::I64, static_cast<int64_t>(value)),
                    vir::Type::F64);
            uint64_t narrow = ((value >> 32) & 0x80000000U) | 0x7f800000U |
                              ((value >> 29) & 0x7fffffU);
            return b->bitcast(
                b->integer(vir::Type::I32, static_cast<int64_t>(narrow)),
                vir::Type::F32);
        }
        return b->floating(::codegen::gen::scalar_type(s), d);
    }
    return b->integer(::codegen::gen::scalar_type(s),
                      static_cast<int64_t>(value));
}

Value Emitter::value(SemanticIndex index)
{
    if (Optional<const Saved &> x = saved_node(index); x && x->value)
        return x->value;
    const SemanticNode &n = node(index);
    if (n.category != ValueCategory::Prvalue)
        return refused("a glvalue where a value is read");
    Scalar s = Scalar::I64;
    if (!scalar_of(n.type, s))
        return refused("a value that is not a scalar");
    switch (n.kind) {
    case SemanticNode::Kind::VaArg: {
        Address from;
        if (!va_argument(n, from))
            return {};
        return b->load({.address = from.at, .scalar = s, .align = from.align});
    }
    case SemanticNode::Kind::Constant: {
        auto constant_node = n.as<SemanticNode::Kind::Constant>();
        if (n.evaluation != Constness::Constant) {
            /* [lex.fcon] Apple's long double literal outside double's
               range: rounded here */
            if (apple_long_double(n.type)) {
                OwnedBuffer spelled;
                a.token_spelling(n.at, spelled.get());
                size_t length = spelled.size();
                if (length && (spelled.data()[length - 1] == 'l' ||
                               spelled.data()[length - 1] == 'L'))
                    return b->floating(
                        vir::Type::F64,
                        common::softfloat_to_double(
                            common::softfloat_parse_with_precision(
                                spelled.data(), length - 1, 53)));
            }
            return refused("a constant whose value analysis does not know");
        }
        if (data_member_pointer(n.type)) {
            /* [expr.type.conv]/2: T() of a pointer to member is null */
            if (!constant_node.constant())
                return b->integer(::codegen::gen::scalar_type(s), -1);
            return refused("a constant pointer to member");
        }
        return constant(s, constant_node.constant());
    }
    case SemanticNode::Kind::Conversion:
        return conversion(n);
    case SemanticNode::Kind::Zero:
        /* [dcl.init]/6.1: a scalar's zero */
        if (data_member_pointer(n.type))
            return b->integer(::codegen::gen::scalar_type(s), -1);
        if (s == Scalar::Ptr)
            return b->integer(vir::Type::Ptr, 0);
        if (s == Scalar::F32 || s == Scalar::F64)
            return b->floating(::codegen::gen::scalar_type(s), 0);
        return b->integer(::codegen::gen::scalar_type(s), 0);
    case SemanticNode::Kind::MemberPointer: {
        if (!data_member_pointer(n.type))
            return refused("a pointer to member function");
        return b->integer(::codegen::gen::scalar_type(s),
                          static_cast<int64_t>(a.member_pointer_offset(
                              a.field_of(n.entity_a()))));
    }
    case SemanticNode::Kind::Unary: {
        auto unary_node = n.as<SemanticNode::Kind::Unary>();
        Value v = value(unary_node.operand());
        if (!v)
            return {};
        switch (preprocessing_op_or_punc_primary(n.operator_token())) {
        case PreprocessingOpOrPunc::Plus:
            return v;
        case PreprocessingOpOrPunc::Minus:
            return b->negate(v);
        case PreprocessingOpOrPunc::Tilde:
            return b->binary(::codegen::gen::Binary::Xor, v,
                             b->integer(v.type, -1), false, false);
        case PreprocessingOpOrPunc::Exclamation:
            return b->compare(Compare::Eq, v, b->integer(v.type, 0), false);
        default:
            return refused("a unary operator");
        }
    }
    case SemanticNode::Kind::Address: {
        /* [expr.unary.op]/3: the address of the object or function */
        Address x;
        if (!address_of(n.as<SemanticNode::Kind::Address>().operand(), x))
            return {};
        return x.at;
    }
    case SemanticNode::Kind::NewObject:
        return new_object(n);
    case SemanticNode::Kind::ArraySize:
        return array_size(n);
    case SemanticNode::Kind::VariableSize: {
        Value bytes = variable_size(n);
        if (!bytes)
            return {};
        return b->convert(bytes, Scalar::U64, s);
    }
    case SemanticNode::Kind::ArrayCount:
        if (!array_count)
            return refused("an array count outside new or delete");
        return b->convert(array_count, Scalar::U64, s);
    case SemanticNode::Kind::ArrayIndex:
        if (!array_index)
            return refused("an array index outside an array loop");
        return b->convert(array_index, Scalar::I64, s);
    case SemanticNode::Kind::DefaultArgument:
    case SemanticNode::Kind::DefaultMemberInitializer: {
        CallSite site(*this, n);
        size_t mark = locals.size();
        Value v;
        /* (a default argument's second operand is its call site, not a
           `this`) */
        if (n.kind == SemanticNode::Kind::DefaultArgument ||
            bind_aggregate_this(n))
            v = value(n.children()[0]);
        locals.resize(mark);
        return v;
    }
    case SemanticNode::Kind::ComplexPart: {
        auto complex_part_node = n.as<SemanticNode::Kind::ComplexPart>();
        Address x;
        if (n.op > 1 || !complex(node(complex_part_node.operand()).type))
            return refused("a part of this complex");
        if (!object_bytes(complex_part_node.operand(), x))
            return {};
        uint64_t at = n.op * a.size_of_type(n.type);
        return b->load({.address = b->offset(x.at, static_cast<int64_t>(at)),
                        .scalar = s,
                        .align = align_at(x.align, at)});
    }
    case SemanticNode::Kind::SourceLocation: {
        SourceLocationValue made;
        if (!r.unit.source_location(n, call_site_at, call_site_function, &made))
            return refused("SourceLocation");
        if (!made.reference)
            return constant(s, made.number);
        return b->symbol_address(made.reference);
    }
    case SemanticNode::Kind::LabelAddress: {
        auto label_address_node = n.as<SemanticNode::Kind::LabelAddress>();
        if (!inlined.empty()) {
            refuse("a label's address in an always_inline function");
            return {};
        }
        auto identifier =
            static_cast<uint32_t>(label_address_node.identifier());
        uint32_t reference = r.unit.label_address(identifier);
        if (!reference) {
            refuse("a label address without a label");
            return {};
        }
        /* (a label placed before its address was taken is named now) */
        NamedLabel &named = named_label(identifier);
        if (named.placed && !named.referenced) {
            b->named_label(named.label, reference);
            named.referenced = true;
        }
        return b->symbol_address(reference);
    }
    case SemanticNode::Kind::Allocated:
        if (!allocated)
            return refused("an allocated pointer outside new or delete");
        return allocated;
    case SemanticNode::Kind::Binary:
        return binary(n);
    case SemanticNode::Kind::LogicalAnd:
    case SemanticNode::Kind::LogicalOr:
        return logical(n);
    case SemanticNode::Kind::Conditional:
        return conditional(n);
    case SemanticNode::Kind::Comma:
        if (!discard(n.as<SemanticNode::Kind::Comma>().left()))
            return {};
        return value(n.as<SemanticNode::Kind::Comma>().right());
    case SemanticNode::Kind::StatementExpression: {
        auto statement_expression_node =
            n.as<SemanticNode::Kind::StatementExpression>();
        Value v;
        if (!statement_expression(n, [&] {
                v = value(statement_expression_node.result());
                return v.id != 0;
            }))
            return {};
        return v;
    }
    case SemanticNode::Kind::Subscript: {
        auto subscript_node = n.as<SemanticNode::Kind::Subscript>();
        /* [ext:gnu_vector_size] a prvalue vector's lane */
        Address x;
        if (!vector(node(subscript_node.base()).type) || !subscript(n, x))
            return refused("subscript");
        return b->load({.address = x.at, .scalar = s, .align = x.align});
    }
    case SemanticNode::Kind::Call:
        return call(n);
    case SemanticNode::Kind::VectorShuffle:
        return scalar_builtin(n, s);
    case SemanticNode::Kind::Increment: {
        Place p;
        return increment(n, p);
    }
    default:
        return refused(semantic_kind_name(n.kind));
    }
}

Place Emitter::pair_word(const Address &x, uint32_t word)
{
    Scalar s = Scalar::Ptr;
    if (word)
        s = Scalar::I64;
    return {.address = b->offset(x.at, static_cast<int64_t>(word) * 8),
            .scalar = s,
            .align = 8};
}

/* [abi:member-function-pointers], as the C lowering has it
   (member-pointers.cpp): arm64's virtual function has its vtable offset in
   ptr, adj's low bit set and the this adjustment shifted left by one;
   x86-64's has the offset plus one in ptr and the adjustment in adj */
bool Emitter::initialize_member_function(const Address &x, SemanticIndex init)
{
    const SemanticNode &n = node(init);
    /* (Microsoft's, of a class with one base at most and no virtual
       bases, is the function's address alone: 8 bytes) */
    /* (with more than one base, and no virtual base: the function and an int
       this adjustment, 16 bytes) */
    uint64_t size = member_function_size;
    if (r.windows && size != 8 && size != 16)
        return refuse("a pointer to member function of more than a word");
    auto words = [&](Value ptr, int64_t adj) {
        b->store(pair_word(x, 0), ptr);
        if (!r.windows || size == 16)
            b->store(pair_word(x, 1), b->integer(vir::Type::I64, adj));
        return true;
    };
    switch (n.kind) {
    case SemanticNode::Kind::Zero:
        return words(b->integer(vir::Type::Ptr, 0), 0);
    case SemanticNode::Kind::MemberPointer: {
        const Entity &f = a.entity_table[n.entity_a()];
        if (f.virtual_ && r.windows) {
            SymbolIndex thunk = r.unit.vcall_thunk_of(n.entity_a());
            if (!thunk)
                return refuse("a pointer to a virtual member function "
                              "without a thunk");
            return words(b->symbol_address(thunk.index), 0);
        }
        if (f.virtual_) {
            auto slot = static_cast<int64_t>(f.details().vtable_slot) *
                            static_cast<int64_t>(a.pointer_size()) +
                        (1 - adj_shift());
            auto first_operand_10808 = b->convert(
                b->integer(vir::Type::I64, slot), Scalar::I64, Scalar::Ptr);
            auto second_operand_10808 = adj_shift();
            return words(first_operand_10808, second_operand_10808);
        }
        SymbolIndex symbol = r.unit.symbol_of(n.entity_a());
        if (!symbol)
            return refuse("a member function without a symbol");
        return words(b->symbol_address(symbol.index), 0);
    }
    case SemanticNode::Kind::DefaultArgument:
    case SemanticNode::Kind::DefaultMemberInitializer: {
        CallSite site(*this, n);
        return initialize_member_function(x, n.children()[0]);
    }
    case SemanticNode::Kind::InitializerList: {
        auto initializer_list_node =
            n.as<SemanticNode::Kind::InitializerList>();
        if (!initializer_list_node.elements_count())
            return words(b->integer(vir::Type::Ptr, 0), 0);
        if (initializer_list_node.elements_count() != 1)
            return refuse("a list of a pointer to member function");
        return initialize_member_function(
            x, a.semantics.nodes(initializer_list_node.elements_first())[0]);
    }
    case SemanticNode::Kind::Constant:
        /* [expr.type.conv]/2: T() is the null value */
        if (n.as<SemanticNode::Kind::Constant>().constant())
            break;
        return words(b->integer(vir::Type::Ptr, 0), 0);
    case SemanticNode::Kind::Comma:
        return discard(n.as<SemanticNode::Kind::Comma>().left()) &&
               initialize_member_function(
                   x, n.as<SemanticNode::Kind::Comma>().right());
    case SemanticNode::Kind::Conditional: {
        auto conditional_node = n.as<SemanticNode::Kind::Conditional>();
        if (n.category != ValueCategory::Prvalue ||
            !conditional_node.when_true())
            break;
        Counted conditionally(branches);
        Label then = b->label(), otherwise = b->label(), done = b->label();
        if (!condition(conditional_node.condition(), then, otherwise))
            return false;
        b->place(then);
        if (!initialize_member_function(x, conditional_node.when_true()))
            return false;
        b->branch(done);
        b->place(otherwise);
        if (!initialize_member_function(x, conditional_node.when_false()))
            return false;
        b->place(done);
        return true;
    }
    case SemanticNode::Kind::Call:
        if (n.category == ValueCategory::Prvalue)
            return call(n, x).id != 0;
        break;
    case SemanticNode::Kind::Conversion:
        switch (n.conversion()) {
        case ConversionKind::NullMemberPointer:
            return discard(n.as<SemanticNode::Kind::Conversion>().operand()) &&
                   words(b->integer(vir::Type::Ptr, 0), 0);
        case ConversionKind::MemberPointerQualification:
            return initialize_member_function(
                x, n.as<SemanticNode::Kind::Conversion>().operand());
        case ConversionKind::MemberPointerToDerived:
        case ConversionKind::MemberPointerToBase: {
            auto conversion = n.as<SemanticNode::Kind::Conversion>();
            uint64_t from = a.size_of_type(node(conversion.operand()).type);
            /* (Windows x64: a class of one base at most has a word where one
               of more has two.  A base of the latter gets the function
               alone: its pointers carry no adjustment, so it is built in
               full and the adjustment dropped) */
            if (r.windows && member_function_size == 8 && from == 16) {
                Address whole = {.at = b->slot(16, 8), .align = 8};
                member_function_size = from;
                bool built =
                    initialize_member_function(whole, conversion.operand());
                member_function_size = 8;
                if (!built)
                    return false;
                b->copy(x.at, x.align, whole.at, whole.align, 8);
                return true;
            }
            if (!initialize_member_function(x, conversion.operand()))
                return false;
            if (r.windows && member_function_size == 16 && from == 8)
                b->store(pair_word(x, 1), b->integer(vir::Type::I64, 0));
            if (r.windows && member_function_size != 16) {
                if (conversion.offset())
                    return refuse("a pointer to member function moved to "
                                  "another class on Windows x64");
                return true;
            }
            auto by = static_cast<int64_t>(
                          n.as<SemanticNode::Kind::Conversion>().offset()) *
                      (1 + adj_shift());
            if (n.conversion() == ConversionKind::MemberPointerToBase)
                by = -by;
            Place adj = pair_word(x, 1);
            b->store(adj,
                     b->binary(::codegen::gen::Binary::Add, b->load(adj),
                               b->integer(vir::Type::I64, by), false, false));
            return true;
        }
        case ConversionKind::LvalueToRvalue: {
            const SemanticNode &object =
                node(n.as<SemanticNode::Kind::Conversion>().operand());
            if (object.kind == SemanticNode::Kind::Entity) {
                const Entity &v = a.entity_table[object.entity_a()];
                if (v.kind == Entity::Kind::Variable && !v.automatic &&
                    v.usable == Constness::Constant)
                    return refuse("a read of a constant pointer variable");
            }
            Address from;
            if (!address_of(n.as<SemanticNode::Kind::Conversion>().operand(),
                            from))
                return false;
            b->copy(x.at, x.align, from.at, from.align, a.size_of_type(n.type));
            return true;
        }
        default:
            break;
        }
        break;
    default:
        break;
    }
    /* a glvalue's pair */
    if (n.category != ValueCategory::Prvalue) {
        Address from;
        if (!address_of(init, from))
            return false;
        b->copy(x.at, x.align, from.at, from.align, 16);
        return true;
    }
    return refuse("a pointer to member function of this form");
}

/* [abi:member-function-pointers] null: ptr is null and adj is even */
Value Emitter::member_function_test(SemanticIndex index)
{
    Address x;
    if (!object_bytes(index, x))
        return {};
    Value ptr = truth(b->load(pair_word(x, 0)), Scalar::Ptr);
    if (!adj_shift() || r.windows)
        return ptr;
    Value odd = b->binary(::codegen::gen::Binary::And, b->load(pair_word(x, 1)),
                          b->integer(vir::Type::I64, 1), false, false);
    return b->binary(::codegen::gen::Binary::Or, ptr, truth(odd, Scalar::I64),
                     false, false);
}

/* [abi:member-function-pointers] equal if ptr is, and adj is or both are
   null */
Value Emitter::member_function_equality(const SemanticNode &n)
{
    auto binary_node = n.as<SemanticNode::Kind::Binary>();
    auto op = preprocessing_op_or_punc_primary(n.operator_token());
    if (op != PreprocessingOpOrPunc::EqualEqual &&
        op != PreprocessingOpOrPunc::ExclamationEqual)
        return refused("an operator on pointers to member functions");
    Address x, y;
    if (!object_bytes(binary_node.left(), x) ||
        !object_bytes(binary_node.right(), y))
        return {};
    Value p = b->load(pair_word(x, 0)), q = b->load(pair_word(y, 0));
    if (r.windows && a.size_of_type(node(binary_node.left()).type) == 8) {
        Value same = b->compare(Compare::Eq, p, q, false);
        if (op == PreprocessingOpOrPunc::EqualEqual)
            return same;
        return b->compare(Compare::Eq, same, b->integer(same.type, 0), false);
    }
    Value i = b->load(pair_word(x, 1)), j = b->load(pair_word(y, 1));
    if (r.windows) {
        /* (null: the function alone) */
        Value null =
            b->compare(Compare::Eq, p, b->integer(vir::Type::Ptr, 0), false);
        Value adj =
            b->binary(::codegen::gen::Binary::Or,
                      b->compare(Compare::Eq, i, j, false), null, false, false);
        Value equal =
            b->binary(::codegen::gen::Binary::And,
                      b->compare(Compare::Eq, p, q, false), adj, false, false);
        if (op == PreprocessingOpOrPunc::EqualEqual)
            return equal;
        return b->compare(Compare::Eq, equal, b->integer(equal.type, 0), false);
    }
    Value zero = b->integer(vir::Type::I64, 0);
    Value either = b->binary(::codegen::gen::Binary::Or, i, j, false, false);
    Value odd = b->binary(::codegen::gen::Binary::And, either,
                          b->integer(vir::Type::I64, 1), false, false);
    Value null =
        b->compare(Compare::Eq, p, b->integer(vir::Type::Ptr, 0), false);
    if (adj_shift())
        null =
            b->binary(::codegen::gen::Binary::And, null,
                      b->compare(Compare::Eq, odd, zero, false), false, false);
    Value adj =
        b->binary(::codegen::gen::Binary::Or,
                  b->compare(Compare::Eq, i, j, false), null, false, false);
    Value equal =
        b->binary(::codegen::gen::Binary::And,
                  b->compare(Compare::Eq, p, q, false), adj, false, false);
    if (op == PreprocessingOpOrPunc::EqualEqual)
        return equal;
    return b->compare(Compare::Eq, equal, b->integer(equal.type, 0), false);
}

/* [expr.mptr.oper]/6: the object, then the pointer, then the arguments;
   the this adjustment added, and a virtual function read from the adjusted
   object's table */
Value Emitter::member_function_call(const SemanticNode &n,
                                    Optional<const Address &> into)
{
    auto call_node = n.as<SemanticNode::Kind::Call>();
    const SemanticNode &access = node(call_node.callee());
    auto pointed = access.as<SemanticNode::Kind::MemberPointerAccess>();
    QualifiedType pointer = node(pointed.pointer()).type;
    if (!member_function_pointer(pointer))
        return refused("a call through a pointer to member function");
    QualifiedType function_type = record(pointer).operand;
    Value object = value(pointed.object());
    if (!object)
        return {};
    Address pair;
    if (!object_bytes(pointed.pointer(), pair))
        return {};
    /* (its value before the arguments, which may assign the variable) */
    Value ptr = b->load(pair_word(pair, 0));
    if (r.windows) {
        uint64_t size = a.size_of_type(pointer);
        if (size != 8 && size != 16)
            return refused("a pointer to member function of more than a word");
        if (size == 16)
            object = b->offset(object, b->load(pair_word(pair, 1)));
        NodeList own = a.semantics.nodes(call_node.arguments_first());
        return call_symbol(ptr, function_type,
                           record(function_type).non_throwing, object, own,
                           into);
    }
    Value adj = b->load(pair_word(pair, 1));
    Value one = b->integer(vir::Type::I64, 1);
    Value by = adj;
    if (adj_shift())
        by = b->binary(::codegen::gen::Binary::Shr, adj, one, true, false);
    object = b->offset(object, by);
    Place callee = {
        .address = b->slot(8, 8), .scalar = Scalar::Ptr, .align = 8};
    b->store(callee, ptr);
    Label through_table = b->label(), done = b->label();
    Value flags = adj;
    if (!adj_shift())
        flags = b->convert(ptr, Scalar::Ptr, Scalar::I64);
    Value odd =
        b->binary(::codegen::gen::Binary::And, flags, one, false, false);
    b->branch_if(truth(odd, Scalar::I64), through_table, done);
    b->place(through_table);
    Value table =
        b->load({.address = object, .scalar = Scalar::Ptr, .align = 8});
    Value slot = b->convert(ptr, Scalar::Ptr, Scalar::I64);
    if (!adj_shift())
        slot = b->binary(::codegen::gen::Binary::Sub, slot, one, false, false);
    Value entry = b->offset(table, slot);
    b->store(callee,
             b->load({.address = entry, .scalar = Scalar::Ptr, .align = 8}));
    b->branch(done);
    b->place(done);
    NodeList items = a.semantics.nodes(call_node.arguments_first());
    Value target = b->load(callee);
    return call_symbol(target, function_type,
                       record(function_type).non_throwing, object, items, into);
}

/* an object holding the bytes of the expression: the glvalue's own, or a
   prvalue's stored */
bool Emitter::object_bytes(SemanticIndex index, Address &x)
{
    const SemanticNode &n = node(index);
    if (n.category != ValueCategory::Prvalue)
        return address_of(index, x);
    if (in_memory(n.type))
        return materialize(index, x);
    Scalar s = Scalar::I64;
    if (!scalar_of(n.type, s))
        return refuse("a bit cast of what is not built yet");
    Value v = value(index);
    if (!v)
        return false;
    uint32_t size = ::codegen::gen::scalar_size(s);
    x = {.at = b->slot(size, size), .align = size};
    b->store({.address = x.at, .scalar = s, .align = size}, v);
    return true;
}

Value Emitter::conversion(const SemanticNode &n)
{
    auto conversion_node = n.as<SemanticNode::Kind::Conversion>();
    Scalar to = Scalar::I64, from = Scalar::I64;
    scalar_of(n.type, to);
    /* [ext:clang_vla] a cast to a variably modified type evaluates the
       bounds its type-id writes */
    if (a.has_variable_bound(n.type) &&
        !a.has_variable_bound(node(conversion_node.operand()).type) &&
        !evaluate_bounds(n.type))
        return {};
    switch (n.conversion()) {
    case ConversionKind::LvalueToRvalue: {
        /* [basic.def.odr]/4: a variable usable in constant expressions
           whose value is read is not odr-used: its value (a static data
           member initialized in its class has no definition to load) */
        /* ([expr.ref]/1: a static member named through an object is a
           comma, its left operand evaluated) */
        SemanticIndex read = conversion_node.operand();
        while (node(read).kind == SemanticNode::Kind::Comma) {
            if (!discard(node(read).as<SemanticNode::Kind::Comma>().left()))
                return {};
            read = node(read).as<SemanticNode::Kind::Comma>().right();
        }
        const SemanticNode &object = node(read);
        if (this_value && object.kind == SemanticNode::Kind::Entity &&
            object.entity_a() == this_entity)
            return this_value;
        if (object.kind == SemanticNode::Kind::Subscript &&
            bool_vector(
                node(object.as<SemanticNode::Kind::Subscript>().base()).type))
            return bool_lane(object, to);
        if (record(object.type).kind == Type::Kind::Atomic) {
            Scalar held = Scalar::I64;
            if (!scalar_of(record(object.type).operand, held) || held != to ||
                held == Scalar::Bool)
                return refused("a read of this atomic");
            /* (a constexpr one is folded by the C lowering: not here) */
            if (object.kind == SemanticNode::Kind::Entity &&
                a.entity_table[object.entity_a()].usable == Constness::Constant)
                return refused("a read of a constant atomic");
            Address x;
            if (!address_of(read, x))
                return {};
            Value loaded = b->atomic_load(atomic_place(x.at, held));
            /* (SPEC-vir.md: a narrow atomic gives its bytes zero-extended) */
            if (::codegen::gen::scalar_size(held) < 4)
                return b->convert(loaded, Scalar::I32, held);
            return atomic_value(loaded, held);
        }
        /* [dcl.init.list]/5: a std::initializer_list's pointer to its
           backing array */
        if (object.kind == SemanticNode::Kind::CompoundLiteral &&
            record(object.type).kind == Type::Kind::Array) {
            Address array;
            if (!address_of(read, array))
                return {};
            return array.at;
        }
        /* [expr.const]: a read that is a constant expression (a member of
           a constexpr object) is its value, which clang folds */
        /* (a reference's entity keeps no value of its referee, which may
           change: read through it) */
        QualifiedType referee;
        bool through_reference =
            object.kind == SemanticNode::Kind::Entity &&
            referee_of(a.entity_table[object.entity_a()].type, referee);
        if (n.evaluation == Constness::Constant && to != Scalar::Ptr &&
            !data_member_pointer(n.type) && !through_reference)
            return constant(to, conversion_node.offset());
        if (object.kind == SemanticNode::Kind::Entity) {
            const Entity &x = a.entity_table[object.entity_a()];
            if (x.kind == Entity::Kind::Variable && !through_reference &&
                !x.type.cv().has(cv_volatile)) {
                /* [expr.const]: a constexpr pointer's or pointer to
                   member's read is its initializer, as the C lowering's:
                   the variable is not odr-used */
                bool address = record(x.type).kind == Type::Kind::Pointer ||
                               data_member_pointer(x.type);
                /* (an internal const pointer's constant initializer too,
                   as clang folds it and drops the variable) */
                /* (a function's name converted: not the result of a call
                   that is converted, which runs once at initialization) */
                bool function_name = false;
                if (x.definition &&
                    node(x.definition).kind == SemanticNode::Kind::Conversion &&
                    node(x.definition).conversion() ==
                        ConversionKind::FunctionToPointer)
                    function_name =
                        node(node(x.definition)
                                 .as<SemanticNode::Kind::Conversion>()
                                 .operand())
                            .kind == SemanticNode::Kind::Entity;
                bool folded =
                    x.constexpr_ ||
                    (!x.automatic &&
                     x.linkage_of_name != Entity::Linkage::External &&
                     x.type.cv().has(cv_const) && x.definition &&
                     (node(x.definition).evaluation == Constness::Constant ||
                      function_name));
                if (address && folded && x.definition &&
                    node(x.definition).category == ValueCategory::Prvalue &&
                    record(node(x.definition).type).kind == record(x.type).kind)
                    return value(x.definition);
                if (x.usable == Constness::Constant) {
                    const Type &k = record(x.type);
                    if (k.kind == Type::Kind::Fundamental &&
                        k.fundamental == FundamentalType::StdNullptrT)
                        return b->integer(vir::Type::Ptr, 0);
                    if (to == Scalar::Ptr || data_member_pointer(x.type))
                        return refused("a read of a constant pointer variable");
                    return constant(to, x.value);
                }
                /* (the C walker folds an internal const arithmetic
                   variable from its constant initializer: a load would
                   keep the definition, which clang drops; a member or an
                   element is loaded by both) */
                if (!x.automatic &&
                    x.linkage_of_name != Entity::Linkage::External &&
                    x.type.cv().has(cv_const) && !address && x.definition) {
                    const SemanticNode &d = node(x.definition);
                    Scalar held = Scalar::I64;
                    if (d.category == ValueCategory::Prvalue &&
                        d.evaluation == Constness::Constant &&
                        scalar_of(d.type, held) && held == to)
                        return constant(to, d.value);
                }
            }
        }
        if (holds_bit_field(read))
            return conditional_read(read);
        Place p;
        if (!place(read, p))
            return {};
        return b->load(p);
    }
    case ConversionKind::VectorCast:
    case ConversionKind::BitCast: {
        /* [bit.cast], [ext:gnu_vector_size]: the source's bytes read as
           the destination */
        Address source;
        if (!object_bytes(conversion_node.operand(), source))
            return {};
        return b->load(
            {.address = source.at, .scalar = to, .align = source.align});
    }
    case ConversionKind::DerivedToBase:
    case ConversionKind::BaseToDerived: {
        /* [conv.ptr]/3, [expr.static.cast]/11: a non-virtual base's
           offset added or subtracted; a null pointer stays one */
        const Entity &base = a.entity_table[n.entity_b()];
        if (base.virtual_base &&
            n.conversion() == ConversionKind::DerivedToBase)
            return virtual_base_pointer(n);
        if (base.virtual_base)
            return refused("a conversion to or from a virtual base");
        Value v = value(conversion_node.operand());
        if (!v)
            return {};
        auto offset = static_cast<int64_t>(base.details().offset);
        if (!offset)
            return v;
        if (n.conversion() == ConversionKind::BaseToDerived)
            offset = -offset;
        /* (the offset times whether the pointer is not null: no branch) */
        Value nonnull = b->convert(
            b->compare(Compare::Ne, v, b->integer(vir::Type::Ptr, 0), false),
            Scalar::U32, Scalar::I64);
        return b->offset(v, b->binary(::codegen::gen::Binary::Mul, nonnull,
                                      b->integer(vir::Type::I64, offset), false,
                                      false));
    }
    case ConversionKind::PointerToIntegral:
    case ConversionKind::IntegralToPointer:
    case ConversionKind::Integral:
    case ConversionKind::Floating:
    case ConversionKind::FloatingIntegral: {
        if (Wide w = wide_kind(node(conversion_node.operand()).type);
            w != Wide::None) {
            Address source;
            if (!wide_operand(conversion_node.operand(), source))
                return {};
            return wide_to_scalar(source, w, to);
        }
        if (!scalar_of(node(conversion_node.operand()).type, from))
            return refused("a conversion from a type that is not a scalar");
        Value v = value(conversion_node.operand());
        if (!v)
            return {};
        if (to == Scalar::Bool)
            return truth(v, from);
        return b->convert(v, from, to);
    }
    case ConversionKind::Boolean: {
        if (member_function_pointer(node(conversion_node.operand()).type))
            return member_function_test(conversion_node.operand());
        if (Wide w = wide_kind(node(conversion_node.operand()).type);
            w != Wide::None) {
            Address source;
            if (!wide_operand(conversion_node.operand(), source))
                return {};
            return wide_truth(source, w);
        }
        if (!scalar_of(node(conversion_node.operand()).type, from))
            return refused("a conversion from a type that is not a scalar");
        Value v = value(conversion_node.operand());
        if (!v)
            return {};
        if (data_member_pointer(node(conversion_node.operand()).type))
            return b->compare(Compare::Ne, v,
                              b->integer(::codegen::gen::scalar_type(from), -1),
                              false);
        return truth(v, from);
    }
    case ConversionKind::DynamicCast:
        return dynamic_cast_pointer(n);
    case ConversionKind::DynamicCastReference:
        return dynamic_cast_reference(n);
    case ConversionKind::NullMemberPointer: {
        Scalar null_width = Scalar::I64;
        if (!data_member_pointer(n.type) || !scalar_of(n.type, null_width))
            return refused("a conversion");
        if (!discard(conversion_node.operand()))
            return {};
        return b->integer(::codegen::gen::scalar_type(null_width), -1);
    }
    case ConversionKind::MemberPointerQualification:
        return value(conversion_node.operand());
    case ConversionKind::MemberPointerToDerived:
    case ConversionKind::MemberPointerToBase: {
        /* [abi:data-member-pointers] the base's offset added or
           subtracted, a null pointer kept */
        Scalar width = Scalar::I64;
        if (!data_member_pointer(n.type) || !scalar_of(n.type, width))
            return refused("a conversion");
        auto by = static_cast<int64_t>(conversion_node.offset());
        if (n.conversion() == ConversionKind::MemberPointerToBase)
            by = -by;
        Value v = value(conversion_node.operand());
        if (!v)
            return {};
        vir::Type word = ::codegen::gen::scalar_type(width);
        Value held =
            b->convert(b->compare(Compare::Ne, v, b->integer(word, -1), false),
                       Scalar::Bool, width);
        Value moved = b->binary(::codegen::gen::Binary::Mul, held,
                                b->integer(word, by), false, false);
        return b->binary(::codegen::gen::Binary::Add, v, moved, false, false);
    }
    case ConversionKind::NullPointer:
        if (!discard(conversion_node.operand()))
            return {};
        return b->integer(vir::Type::Ptr, 0);
    case ConversionKind::ArrayToPointer:
    case ConversionKind::FunctionToPointer: {
        /* [conv.array], [conv.func]: the first element's address, the
           function's */
        Address x;
        if (!address_of(conversion_node.operand(), x))
            return {};
        return x.at;
    }
    case ConversionKind::Pointer:
    case ConversionKind::QualificationCast:
    case ConversionKind::PointerCast:
        return value(conversion_node.operand());
    default:
        return refused("a conversion");
    }
}

/* [expr.dynamic.cast]/7, /8: a null pointer stays one; to void * the most
   derived object, the offset to top ([abi:vtable-components]) from this
   one, else __dynamic_cast ([abi:dynamic_cast]) */
Value Emitter::dynamic_cast_pointer(const SemanticNode &n)
{
    auto conversion_node = n.as<SemanticNode::Kind::Conversion>();
    const Type &to = record(record(n.type).operand);
    bool to_void = to.kind == Type::Kind::Fundamental &&
                   to.fundamental == FundamentalType::Void;
    uint32_t source_info = 0, target_info = 0, function = 0, bad_cast = 0;
    if (!to_void &&
        !r.unit.dynamic_cast_symbols(
            record(node(conversion_node.operand()).type).operand.unqualified(),
            record(n.type).operand.unqualified(), &source_info, &target_info,
            &function, &bad_cast))
        return refused("a dynamic_cast without type information");
    Value v = value(conversion_node.operand());
    if (!v)
        return {};
    Place result = {
        .address = b->slot(8, 8), .scalar = Scalar::Ptr, .align = 8};
    b->store(result, b->integer(vir::Type::Ptr, 0));
    Label there = b->label(), done = b->label();
    b->branch_if(truth(v, Scalar::Ptr), there, done);
    b->place(there);
    if (to_void) {
        Value table =
            b->load({.address = v, .scalar = Scalar::Ptr, .align = 8});
        Value top = b->load({.address = b->offset(table, int64_t{-16}),
                             .scalar = Scalar::I64,
                             .align = 8});
        b->store(result, b->offset(v, top));
    } else {
        Signature signature;
        signature.result(Scalar::Ptr);
        for (int i = 0; i < 3; i++)
            signature.parameter(Scalar::Ptr);
        signature.parameter(Scalar::I64);
        std::array<Value, 4> arguments = {v, b->symbol_address(source_info),
                                          b->symbol_address(target_info),
                                          b->integer(vir::Type::I64, -1)};
        b->store(result, b->call(b->symbol_address(function), signature,
                                 arguments.data(), 4, Scalar::Ptr, true));
    }
    b->branch(done);
    b->place(done);
    return b->load(result);
}

/* [expr.dynamic.cast]/9: on the object's address, never null; where
   __dynamic_cast finds no object, __cxa_bad_cast throws ([abi:dynamic_cast]) */
Value Emitter::dynamic_cast_reference(const SemanticNode &n)
{
    auto conversion_node = n.as<SemanticNode::Kind::Conversion>();
    uint32_t source_info = 0, target_info = 0, function = 0, bad_cast = 0;
    if (!r.unit.dynamic_cast_symbols(
            record(node(conversion_node.operand()).type).operand.unqualified(),
            record(n.type).operand.unqualified(), &source_info, &target_info,
            &function, &bad_cast))
        return refused("a dynamic_cast without type information");
    Value v = value(conversion_node.operand());
    if (!v)
        return {};
    Signature signature;
    signature.result(Scalar::Ptr);
    for (int i = 0; i < 3; i++)
        signature.parameter(Scalar::Ptr);
    signature.parameter(Scalar::I64);
    std::array<Value, 4> arguments = {v, b->symbol_address(source_info),
                                      b->symbol_address(target_info),
                                      b->integer(vir::Type::I64, -1)};
    Value found = b->call(b->symbol_address(function), signature,
                          arguments.data(), 4, Scalar::Ptr, true);
    Place held = {.address = b->slot(8, 8), .scalar = Scalar::Ptr, .align = 8};
    b->store(held, found);
    Label missing = b->label(), done = b->label();
    b->branch_if(truth(found, Scalar::Ptr), done, missing);
    b->place(missing);
    Label pad;
    if (r.exceptions && !unwind_pad(pad))
        return refused("a call that may throw where an exception needs a "
                       "landing pad");
    Signature none;
    b->unwind_to(pad);
    b->call(b->symbol_address(bad_cast), none, Scalar::Ptr, false);
    b->unwind_to({});
    b->trap();
    b->place(done);
    return b->load(held);
}

/* [class.mi]/4: a virtual base is where the object's virtual table says
   ([abi:vtable-components] vbase offset); a null pointer stays one */
Value Emitter::virtual_base_pointer(const SemanticNode &n)
{
    auto conversion_node = n.as<SemanticNode::Kind::Conversion>();
    const Entity &base = a.entity_table[n.entity_b()];
    EntityIndex v = record(base.type).entity;
    Value object = value(conversion_node.operand());
    if (!object)
        return {};
    /* [class.cdtor]: in a complete object variant *this is a complete
       object, whose layout gives the offset */
    if ((r.variant == 1 || r.variant == 3) &&
        base.enclosing == a.entity_table[r.function].enclosing &&
        at_this(conversion_node.operand()))
        return b->offset(object, static_cast<int64_t>(base.details().offset));
    Place held = {.address = b->slot(8, 8), .scalar = Scalar::Ptr, .align = 8};
    b->store(held, object);
    Label adjust = b->label(), done = b->label();
    b->branch_if(truth(object, Scalar::Ptr), adjust, done);
    b->place(adjust);
    Value moved = vbase_adjusted(object, base.enclosing, v);
    if (!moved)
        return {};
    b->store(held, moved);
    b->branch(done);
    b->place(done);
    return b->load(held);
}

Value Emitter::vbase_adjusted(Value object, EntityIndex k, EntityIndex v)
{
    uint32_t index = VtableLayout{a}.vbase_offset_index(k, v);
    if (!index)
        return refused("a virtual base without a vbase offset");
    Value table =
        b->load({.address = object, .scalar = Scalar::Ptr, .align = 8});
    int64_t slot = -int64_t{index};
    Value offset = b->load({.address = b->offset(table, slot * 8),
                            .scalar = Scalar::I64,
                            .align = 8});
    return b->offset(object, offset);
}

Value Emitter::arithmetic(PreprocessingOpOrPunc op, Value x, Value y, Scalar s)
{
    bool is_signed = ::codegen::gen::scalar_is_signed(s);
    /* [expr.pre]/4: signed overflow is undefined (-fwrapv: it wraps) */
    bool nsw = is_signed && !r.wrapv;
    switch (op) {
    case PreprocessingOpOrPunc::Plus:
        return b->binary(::codegen::gen::Binary::Add, x, y, is_signed, nsw);
    case PreprocessingOpOrPunc::Minus:
        return b->binary(::codegen::gen::Binary::Sub, x, y, is_signed, nsw);
    case PreprocessingOpOrPunc::Star:
        return b->binary(::codegen::gen::Binary::Mul, x, y, is_signed, nsw);
    case PreprocessingOpOrPunc::Slash:
        return b->binary(::codegen::gen::Binary::Div, x, y, is_signed, false);
    case PreprocessingOpOrPunc::Percent:
        return b->binary(::codegen::gen::Binary::Rem, x, y, is_signed, false);
    case PreprocessingOpOrPunc::Ampersand:
        return b->binary(::codegen::gen::Binary::And, x, y, is_signed, false);
    case PreprocessingOpOrPunc::Bar:
        return b->binary(::codegen::gen::Binary::Or, x, y, is_signed, false);
    case PreprocessingOpOrPunc::Caret:
        return b->binary(::codegen::gen::Binary::Xor, x, y, is_signed, false);
    case PreprocessingOpOrPunc::LessLess:
        return b->binary(::codegen::gen::Binary::Shl, x, y, is_signed, false);
    case PreprocessingOpOrPunc::GreaterGreater:
        return b->binary(::codegen::gen::Binary::Shr, x, y, is_signed, false);
    default:
        return refused("a binary operator");
    }
}

Value Emitter::binary(const SemanticNode &n)
{
    auto binary_node = n.as<SemanticNode::Kind::Binary>();
    Scalar left = Scalar::I64, right = Scalar::I64;
    if (member_function_pointer(node(binary_node.left()).type))
        return member_function_equality(n);
    Wide wl = wide_kind(node(binary_node.left()).type),
         wr = wide_kind(node(binary_node.right()).type);
    if (wl != Wide::None || wr != Wide::None) {
        auto op = preprocessing_op_or_punc_primary(n.operator_token());
        bool shift = op == PreprocessingOpOrPunc::LessLess ||
                     op == PreprocessingOpOrPunc::GreaterGreater;
        if (shift && wl == Wide::None &&
            scalar_of(node(binary_node.left()).type, left)) {
            Value x = value(binary_node.left());
            if (!x)
                return {};
            Value count = shift_count(binary_node.right());
            if (!count)
                return {};
            return arithmetic(op, x, b->convert(count, Scalar::I32, left),
                              left);
        }
        Compare c = Compare::Eq;
        if (wl != wr || !comparison_of(op, c))
            return refused("an operator on a wide fundamental type");
        Address x, y;
        if (!wide_operand(binary_node.left(), x) ||
            !wide_operand(binary_node.right(), y))
            return {};
        return wide_compare(c, wl, x, y);
    }
    if (!scalar_of(node(binary_node.left()).type, left) ||
        !scalar_of(node(binary_node.right()).type, right))
        return refused("an operand that is not a scalar");
    if (left == Scalar::Ptr || right == Scalar::Ptr) {
        auto op = preprocessing_op_or_punc_primary(n.operator_token());
        if (op == PreprocessingOpOrPunc::Plus ||
            op == PreprocessingOpOrPunc::Minus)
            return pointer_arithmetic(n, left, right);
    }
    Value x = value(binary_node.left());
    if (!x)
        return {};
    Value y = value(binary_node.right());
    if (!y)
        return {};
    auto op = preprocessing_op_or_punc_primary(n.operator_token());
    /* (pointers compare as addresses, unsigned) */
    bool is_signed = ::codegen::gen::scalar_is_signed(left);
    switch (op) {
    case PreprocessingOpOrPunc::EqualEqual:
        return b->compare(Compare::Eq, x, y, is_signed);
    case PreprocessingOpOrPunc::ExclamationEqual:
        return b->compare(Compare::Ne, x, y, is_signed);
    case PreprocessingOpOrPunc::Less:
        return b->compare(Compare::Lt, x, y, is_signed);
    case PreprocessingOpOrPunc::LessEqual:
        return b->compare(Compare::Le, x, y, is_signed);
    case PreprocessingOpOrPunc::Greater:
        return b->compare(Compare::Gt, x, y, is_signed);
    case PreprocessingOpOrPunc::GreaterEqual:
        return b->compare(Compare::Ge, x, y, is_signed);
    case PreprocessingOpOrPunc::LessLess:
    case PreprocessingOpOrPunc::GreaterGreater:
        /* [expr.shift]/1: the operands are promoted apart; the count in the
           left operand's type */
        y = b->convert(y, right, left);
        break;
    default:
        if (left != right)
            return refused("operands of different types");
        break;
    }
    return arithmetic(op, x, y, left);
}

/* [expr.add]/4, /5: a pointer plus or minus an integer, the difference of
   two pointers in elements */
Value Emitter::pointer_arithmetic(const SemanticNode &n, Scalar left,
                                  Scalar right)
{
    auto binary_node = n.as<SemanticNode::Kind::Binary>();
    bool subtract = preprocessing_op_or_punc_primary(n.operator_token()) ==
                    PreprocessingOpOrPunc::Minus;
    Value x = value(binary_node.left());
    if (!x)
        return {};
    Value y = value(binary_node.right());
    if (!y)
        return {};
    if (left == Scalar::Ptr && right == Scalar::Ptr) {
        const Type &k = record(node(binary_node.left()).type);
        uint64_t size = a.size_of_type(k.operand);
        if (k.kind != Type::Kind::Pointer || !size)
            return refused("a difference of pointers to incomplete types");
        Value bytes = b->difference(x, y);
        Scalar result = Scalar::I64;
        if (!scalar_of(n.type, result))
            return refused("a difference's type");
        /* (the bytes are a multiple of the size, [expr.add]/5: a power of two is an
           arithmetic shift, as clang's exact division, std::vector's size()) */
        if (size != 1 && std::has_single_bit(size))
            bytes =
                b->binary(Binary::Shr, bytes,
                          b->integer(vir::Type::I64, std::countr_zero(size)),
                          true, false);
        else if (size != 1)
            bytes = b->binary(
                Binary::Div, bytes,
                b->integer(vir::Type::I64, static_cast<int64_t>(size)), true,
                false);
        return b->convert(bytes, Scalar::I64, result);
    }
    if (left == Scalar::Ptr)
        return advance(x, node(binary_node.left()).type, y, right, subtract);
    return advance(y, node(binary_node.right()).type, x, left, false);
}

/* a glvalue conditional one of whose operands is a bit-field ([expr.cond]/4:
   `x ? p->a : p->b`, an lvalue of the field's type) */
bool Emitter::holds_bit_field(SemanticIndex index) const
{
    const SemanticNode &n = node(index);
    if (n.kind == SemanticNode::Kind::Member)
        return a.entity_table[n.entity_b()].bit_field;
    if (n.kind != SemanticNode::Kind::Conditional ||
        n.category == ValueCategory::Prvalue)
        return false;
    auto chosen = n.as<SemanticNode::Kind::Conditional>();
    return chosen.when_true() && (holds_bit_field(chosen.when_true()) ||
                                  holds_bit_field(chosen.when_false()));
}

/* the value a glvalue holds, a conditional's read on the path of each
   operand: a bit-field has no address for the conditional to choose */
Value Emitter::conditional_read(SemanticIndex index)
{
    const SemanticNode &n = node(index);
    if (n.kind != SemanticNode::Kind::Conditional ||
        n.category == ValueCategory::Prvalue ||
        !n.as<SemanticNode::Kind::Conditional>().when_true()) {
        Place p;
        if (!place(index, p))
            return {};
        return b->load(p);
    }
    Counted conditionally(branches);
    /* read before condition(): folding can add semantic nodes and move n */
    auto chosen = n.as<SemanticNode::Kind::Conditional>();
    const SemanticIndex test = chosen.condition(), first = chosen.when_true(),
                        second = chosen.when_false();
    Scalar s = Scalar::I64;
    if (!scalar_of(n.type, s))
        return refused("a conditional bit-field read that is not a scalar");
    Label done;
    Place slot;
    temporary(s, done, slot);
    Label then = b->label(), otherwise = b->label();
    if (!condition(test, then, otherwise))
        return {};
    b->place(then);
    Value x = conditional_read(first);
    if (!x)
        return {};
    b->store(slot, x);
    b->branch(done);
    b->place(otherwise);
    Value y = conditional_read(second);
    if (!y)
        return {};
    b->store(slot, y);
    b->place(done);
    return b->load(slot);
}

/* a slot for a value chosen by control flow, and the label after it */
Value Emitter::temporary(Scalar s, Label &done, Place &slot)
{
    uint32_t size = ::codegen::gen::scalar_size(s);
    slot = {.address = b->slot(size, size), .scalar = s, .align = size};
    done = b->label();
    return slot.address;
}

Value Emitter::logical(const SemanticNode &n)
{
    Counted conditionally(branches);
    /* read before condition(): folding can add semantic nodes and move n */
    const SemanticIndex lhs = n.children()[0], rhs = n.children()[1];
    /* [expr.log.and], [expr.log.or]: the second operand only when the first
       does not decide */
    bool is_and = n.kind == SemanticNode::Kind::LogicalAnd;
    Label done;
    Place slot;
    temporary(Scalar::Bool, done, slot);
    Label second = b->label(), decided = b->label();
    /* (&& decides when false, || when true) */
    bool first = false;
    if (is_and)
        first = condition(lhs, second, decided);
    else
        first = condition(lhs, decided, second);
    if (!first)
        return {};
    b->place(decided);
    b->store(slot, b->integer(vir::Type::I32, static_cast<int64_t>(!is_and)));
    b->branch(done);
    b->place(second);
    Scalar s = Scalar::I64;
    if (!scalar_of(node(rhs).type, s))
        return refused("an operand that is not a scalar");
    Value v = value(rhs);
    if (!v)
        return {};
    b->store(slot, truth(v, s));
    b->place(done);
    return b->load(slot);
}

Value Emitter::conditional(const SemanticNode &n)
{
    auto conditional_node = n.as<SemanticNode::Kind::Conditional>();
    Counted conditionally(branches);
    /* a constant condition: only the operand it chooses is built, as
       clang's ConstantFoldsToSimpleInteger, at -O0 too (the other may
       name what is never defined: the kernel's _IOC_TYPECHECK) */
    uint64_t chosen = 0;
    if (conditional_node.when_true() &&
        node(conditional_node.condition()).evaluation == Constness::Constant &&
        r.unit.integer_value(conditional_node.condition(), &chosen)) {
        if (chosen)
            return value(conditional_node.when_true());
        return value(conditional_node.when_false());
    }
    Scalar s = Scalar::I64;
    scalar_of(n.type, s);
    Label done;
    Place slot;
    temporary(s, done, slot);
    if (!conditional_node.when_true()) {
        /* [ext:gnu_conditional_omitted] the first operand, converted (d)
           and evaluated once, is the result when it is nonzero */
        Value first = value(conditional_node.omitted_operand());
        if (!first)
            return {};
        b->store(slot, first);
        Label otherwise = b->label();
        b->branch_if(truth(first, s), done, otherwise);
        b->place(otherwise);
        Value second = value(conditional_node.when_false());
        if (!second)
            return {};
        b->store(slot, second);
        b->place(done);
        return b->load(slot);
    }
    Label then = b->label(), otherwise = b->label();
    if (!condition(conditional_node.condition(), then, otherwise))
        return {};
    b->place(then);
    Value x = value(conditional_node.when_true());
    if (!x)
        return {};
    b->store(slot, x);
    b->branch(done);
    b->place(otherwise);
    Value y = value(conditional_node.when_false());
    if (!y)
        return {};
    b->store(slot, y);
    b->place(done);
    return b->load(slot);
}

/* [class.virtual]/16: the final overrider, whose address the object's
   virtual table holds at the function's slot ([abi:vtable-components]);
   read before the arguments ([expr.call]/8) */
Value Emitter::virtual_call(const SemanticNode &n,
                            Optional<const Address &> into)
{
    auto call_node = n.as<SemanticNode::Kind::Call>();
    if (node(call_node.callee()).kind != SemanticNode::Kind::Entity ||
        !call_node.object())
        return refused("a virtual call of what is not a named function");
    const Entity &f = a.entity_table[node(call_node.callee()).entity_a()];
    auto slot = static_cast<int64_t>(f.details().vtable_slot);
    Value object, callee;
    /* [expr.ass]/1: an assignment's right operand before its object */
    if (call_node.right_first()) {
        late_object = call_node.object();
        late_slot = slot;
    } else {
        object = value(call_node.object());
        if (!object)
            return {};
        callee = virtual_callee(object, slot);
    }
    NodeList items = a.semantics.nodes(call_node.arguments_first());
    pending_tail = tail_node == n;
    psabi_calls({}, n.at, f.type, items);
    return call_symbol(callee, f.type, function_cannot_throw(f), object, items,
                       into);
}

Value Emitter::virtual_callee(Value object, int64_t slot)
{
    Value table =
        b->load({.address = object, .scalar = Scalar::Ptr, .align = 8});
    return b->load({.address = b->offset(table, slot * 8),
                    .scalar = Scalar::Ptr,
                    .align = 8});
}

/* ... of operands of different signedness, one of them 64 bits: each as a
   sign and a magnitude, so that no 64-bit type need hold the exact result */
Value Emitter::mixed_overflow(::codegen::gen::Binary o, Signed x, Signed y,
                              ::codegen::gen::Scalar to, Value &stored)
{
    using ::codegen::gen::Binary;
    using ::codegen::gen::Compare;
    using ::codegen::gen::Scalar;
    Value zero = word(0);
    auto wide = [&](Value flag) {
        return b->convert(flag, Scalar::U32, Scalar::I64);
    };
    auto below = [&](Value l, Value m) {
        return wide(b->compare(Compare::Lt, l, m, false));
    };
    auto differs = [&](Value l, Value m) {
        return wide(b->compare(Compare::Ne, l, m, false));
    };
    /* v, negated if negative (0 or 1) */
    auto negated = [&](Value v, Value negative) {
        Value m = op(Binary::Sub, zero, negative);
        return op(Binary::Sub, op(Binary::Xor, v, m), m);
    };
    auto sign = [&](const Signed &v) {
        if (!v.is_signed)
            return zero;
        return wide(b->compare(Compare::Lt, v.value, zero, true));
    };
    Value xs = sign(x), ys = sign(y);
    Value xm = negated(x.value, xs), ym = negated(y.value, ys);
    if (o == Binary::Sub)
        ys = op(Binary::Xor, ys, word(1));
    Value magnitude, negative, over;
    if (o == Binary::Mul) {
        magnitude = op(Binary::Mul, xm, ym);
        negative = op(Binary::Xor, xs, ys);
        over = differs(b->multiply_high(xm, ym, false), zero);
    } else {
        Value apart = op(Binary::Xor, xs, ys);
        Value sum = op(Binary::Add, xm, ym);
        Value less = below(xm, ym);
        Value difference = negated(op(Binary::Sub, xm, ym), less);
        Value m = op(Binary::Sub, zero, apart);
        magnitude = op(Binary::Xor, sum,
                       op(Binary::And, op(Binary::Xor, sum, difference), m));
        /* of opposite signs: that of the larger */
        negative = op(Binary::Xor, xs, op(Binary::And, apart, less));
        Value wrapped = below(sum, xm);
        Value same_signs = op(Binary::Xor, apart, word(1));
        over = op(Binary::And, wrapped, same_signs);
    }
    stored = negated(magnitude, negative);
    uint32_t bits = ::codegen::gen::scalar_size(to) * 8;
    uint64_t largest = ~uint64_t{0} >> (64 - bits);
    Value out_of_range;
    if (::codegen::gen::scalar_is_signed(to)) {
        largest >>= 1;
        out_of_range =
            below(op(Binary::Add, word(largest), negative), magnitude);
    } else {
        Value too_big = below(word(largest), magnitude);
        Value nonzero = differs(magnitude, zero);
        Value negative_nonzero = op(Binary::And, negative, nonzero);
        out_of_range = op(Binary::Or, too_big, negative_nonzero);
    }
    over = op(Binary::Or, over, out_of_range);
    return b->convert(over, Scalar::I64, Scalar::U32);
}

/* [ext:gnu_library_builtins] __builtin_{,s,u}{add,sub,mul}{,l,ll}_overflow
   and __builtin_addc: the exact result stored truncated, true if it does
   not fit */
Value Emitter::overflow_builtin(const SemanticNode &n, Name name, bool &handled)
{
    auto call_node = n.as<SemanticNode::Kind::Call>();
    NodeList items = a.semantics.nodes(call_node.arguments_first());
    handled = false;
    bool borrow = call_node.arguments_count() == 4 &&
                  (name == "subcb" || name == "subcs" || name == "subc" ||
                   name == "subcl" || name == "subcll");
    bool carry =
        borrow || (call_node.arguments_count() == 4 &&
                   (name == "addcb" || name == "addcs" || name == "addc" ||
                    name == "addcl" || name == "addcll"));
    Binary o = Binary::Add;
    if (!carry) {
        if (call_node.arguments_count() != 3 || !name.contains("_overflow"))
            return {};
        if (name.contains("add"))
            o = Binary::Add;
        else if (name.contains("sub"))
            o = Binary::Sub;
        else if (name.contains("mul"))
            o = Binary::Mul;
        else
            return {};
    }
    QualifiedType pointer = node(items[call_node.arguments_count() - 1]).type;
    if (record(pointer).kind != Type::Kind::Pointer)
        return {};
    Wide w = wide_kind(record(pointer).operand);
    if (!carry && is_int128(w) && wide_kind(node(items[0]).type) == w &&
        wide_kind(node(items[1]).type) == w) {
        handled = true;
        return int128_overflow(items, o, w == Wide::Signed128);
    }
    Scalar left = Scalar::I64, right = Scalar::I64, to = Scalar::I64;
    if (!scalar_of(node(items[0]).type, left) ||
        !scalar_of(node(items[1]).type, right) ||
        !scalar_of(record(pointer).operand, to))
        return {};
    /* a typed form's operands are converted to its type, the result's
       (the analysis leaves them as written) */
    Scalar written_left = left, written_right = right;
    if (!carry && !(name == "add_overflow") && !(name == "sub_overflow") &&
        !(name == "mul_overflow"))
        left = right = to;
    bool left_signed = ::codegen::gen::scalar_is_signed(left);
    bool right_signed = ::codegen::gen::scalar_is_signed(right);
    bool to_signed = ::codegen::gen::scalar_is_signed(to);
    bool same = left_signed == right_signed && left_signed == to_signed;
    bool narrow = ::codegen::gen::scalar_size(left) <= 4 &&
                  ::codegen::gen::scalar_size(right) <= 4;
    handled = true;
    Value x = value(items[0]);
    if (!x)
        return {};
    Value y = value(items[1]);
    if (!y)
        return {};
    Value carried;
    if (carry) {
        carried = value(items[2]);
        if (!carried)
            return {};
    }
    Value out = value(items[call_node.arguments_count() - 1]);
    if (!out)
        return {};
    uint32_t size = ::codegen::gen::scalar_size(to);
    Place result = {.address = out, .scalar = to, .align = size};
    if (carry) {
        /* (unsigned, all of one width) */
        Scalar computed = left;
        if (::codegen::gen::scalar_size(left) < 4)
            computed = Scalar::I32;
        Binary step = Binary::Add;
        if (borrow)
            step = Binary::Sub;
        Value first = b->convert(op(step, x, y), computed, to);
        Value sum = b->convert(op(step, first, carried), computed, to);
        Value over;
        if (borrow) {
            Value below = b->compare(Compare::Lt, x, y, false);
            Value below_carried =
                b->compare(Compare::Lt, first, carried, false);
            over = op(Binary::Or, below, below_carried);
        } else {
            Value wrapped = b->compare(Compare::Lt, first, x, false);
            Value wrapped_again = b->compare(Compare::Lt, sum, first, false);
            over = op(Binary::Or, wrapped, wrapped_again);
        }
        b->store(result, b->convert(over, Scalar::I32, to));
        return sum;
    }
    x = b->convert(b->convert(x, written_left, left), left, Scalar::I64);
    y = b->convert(b->convert(y, written_right, right), right, Scalar::I64);
    Value zero = word(0);
    if (!same && !narrow) {
        Value stored;
        Value over =
            mixed_overflow(o, {.value = x, .is_signed = left_signed},
                           {.value = y, .is_signed = right_signed}, to, stored);
        b->store(result, b->convert(stored, Scalar::I64, to));
        return over;
    }
    Value exact = op(o, x, y);
    /* whether exact is read as a signed number: a sum or difference of
       narrow operands of unsigned types is when the result is */
    bool exact_signed = left_signed || right_signed;
    if (o != Binary::Mul && narrow)
        exact_signed = true;
    if (!narrow)
        exact_signed = to_signed;
    Value over;
    if (!narrow) {
        /* the 64-bit operation's own overflow */
        if (o == Binary::Mul) {
            Value high = b->multiply_high(x, y, to_signed);
            Value expected = zero;
            if (to_signed)
                expected = b->binary(Binary::Shr, exact, word(63), true, false);
            over = b->compare(Compare::Ne, high, expected, false);
        } else if (!to_signed && o == Binary::Add) {
            over = b->compare(Compare::Lt, exact, x, false);
        } else if (!to_signed) {
            over = b->compare(Compare::Lt, x, y, false);
        } else {
            Value other = op(Binary::Xor, y, exact);
            if (o == Binary::Sub)
                other = op(Binary::Xor, x, y);
            over = b->compare(Compare::Lt,
                              op(Binary::And, op(Binary::Xor, x, exact), other),
                              zero, true);
        }
    } else {
        over = b->integer(vir::Type::I32, 0);
    }
    /* then whether the result type holds it */
    if (size < 8) {
        Value back =
            b->convert(b->convert(exact, Scalar::I64, to), to, Scalar::I64);
        over =
            op(Binary::Or, over, b->compare(Compare::Ne, back, exact, false));
    }
    if (exact_signed != to_signed)
        over = op(Binary::Or, over, b->compare(Compare::Lt, exact, zero, true));
    b->store(result, b->convert(exact, Scalar::I64, to));
    return over;
}

/* __builtin_add_overflow, _sub_ and _mul_ with all three operands __int128
   of one signedness: the wrapped result stored, whether it overflowed */
Value Emitter::int128_overflow(NodeList items, Binary o, bool is_signed)
{
    Address x, y;
    if (!wide_operand(items[0], x) || !wide_operand(items[1], y))
        return {};
    Value out = value(items[2]);
    if (!out)
        return {};
    Value xl = word_at(x, 0), xh = word_at(x, 1);
    Value yl = word_at(y, 0), yh = word_at(y, 1);
    Value zero = word(0);
    auto below = [&](Value l, Value than) {
        return b->convert(b->compare(Compare::Lt, l, than, false), Scalar::U32,
                          Scalar::U64);
    };
    auto negative = [&](Value v) {
        return b->compare(Compare::Lt, v, zero, true);
    };
    Value low, high, over;
    if (o == Binary::Add) {
        low = op(Binary::Add, xl, yl);
        Value carry = below(low, xl);
        Value halves = op(Binary::Add, xh, yh);
        high = op(Binary::Add, halves, carry);
        if (is_signed) {
            Value x_flips = op(Binary::Xor, xh, high);
            Value y_flips = op(Binary::Xor, yh, high);
            over = negative(op(Binary::And, x_flips, y_flips));
        } else {
            Value wrapped = b->compare(Compare::Lt, halves, xh, false);
            Value wrapped_again = b->compare(Compare::Lt, high, halves, false);
            over = op(Binary::Or, wrapped, wrapped_again);
        }
    } else if (o == Binary::Sub) {
        low = op(Binary::Sub, xl, yl);
        Value borrow = below(xl, yl);
        Value halves = op(Binary::Sub, xh, yh);
        high = op(Binary::Sub, halves, borrow);
        if (is_signed) {
            Value signs_differ = op(Binary::Xor, xh, yh);
            Value result_flips = op(Binary::Xor, xh, high);
            over = negative(op(Binary::And, signs_differ, result_flips));
        } else {
            Value under = b->compare(Compare::Lt, xh, yh, false);
            Value under_borrow = b->compare(Compare::Lt, halves, borrow, false);
            over = op(Binary::Or, under, under_borrow);
        }
    } else {
        /* the magnitudes' unsigned product, then the sign */
        Value minus = zero;
        auto negated = [&](Value &l, Value &h, Value mask) {
            Value flipped = op(Binary::Xor, l, mask);
            Value borrow = below(flipped, mask);
            l = op(Binary::Sub, flipped, mask);
            h = op(Binary::Sub, op(Binary::Sub, op(Binary::Xor, h, mask), mask),
                   borrow);
        };
        if (is_signed) {
            Value x_sign = b->binary(Binary::Shr, xh, word(63), true, false);
            Value y_sign = b->binary(Binary::Shr, yh, word(63), true, false);
            negated(xl, xh, x_sign);
            negated(yl, yh, y_sign);
            minus = op(Binary::Xor, x_sign, y_sign);
        }
        low = op(Binary::Mul, xl, yl);
        Value carried = b->multiply_high(xl, yl, false);
        Value first = op(Binary::Add, carried, op(Binary::Mul, xl, yh));
        high = op(Binary::Add, first, op(Binary::Mul, xh, yl));
        auto set = [&](Value v) {
            return b->compare(Compare::Ne, v, zero, false);
        };
        Value x_set = set(xh);
        Value y_set = set(yh);
        over = op(Binary::And, x_set, y_set);
        over = op(Binary::Or, over, set(b->multiply_high(xl, yh, false)));
        over = op(Binary::Or, over, set(b->multiply_high(xh, yl, false)));
        over = op(Binary::Or, over,
                  b->compare(Compare::Lt, first, carried, false));
        over =
            op(Binary::Or, over, b->compare(Compare::Lt, high, first, false));
        if (is_signed) {
            /* the magnitude fits: below 2^127, or 2^127 itself negated */
            Value top = word(uint64_t{1} << 63);
            Value past = b->compare(Compare::Lt, top, high, false);
            Value first_operand_12029 =
                b->compare(Compare::Eq, high, top, false);
            auto first_operand_12086 = set(low);
            auto second_operand_12086 =
                b->compare(Compare::Eq, minus, zero, false);
            Value second_operand_12029 =
                op(Binary::Or, first_operand_12086, second_operand_12086);
            Value at =
                op(Binary::And, first_operand_12029, second_operand_12029);
            over = op(Binary::Or, over, op(Binary::Or, past, at));
            negated(low, high, minus);
        }
    }
    b->store({.address = out, .scalar = Scalar::U64, .align = 16}, low);
    b->store(
        {.address = b->offset(out, word(8)), .scalar = Scalar::U64, .align = 8},
        high);
    return over;
}

/* [ext:clang_builtin_functions], [ext:gnu_library_builtins]: the bit
   operations of one integer */
/* the one bits of an i32 or i64; without the instruction, the sums of
   neighbouring bit fields */
Value Emitter::population(Value x)
{
    if (r.popcount)
        return b->bits(vir::Op::Popcnt, x);
    using ::codegen::gen::Binary;
    vir::Type t = x.type;
    auto of = [&](Binary what, Value l, Value m) {
        return b->binary(what, l, m, false, false);
    };
    auto repeated = [&](uint64_t v) {
        if (t == vir::Type::I32)
            v = static_cast<uint32_t>(v);
        return b->integer(t, static_cast<int64_t>(v));
    };
    auto shifted = [&](Value y, uint64_t by) {
        return of(Binary::Shr, y, repeated(by));
    };
    Value halves = shifted(x, 1);
    Value odd_bits = of(Binary::And, halves, repeated(0x5555555555555555));
    x = of(Binary::Sub, x, odd_bits);
    Value pairs = repeated(0x3333333333333333);
    Value low_pairs = of(Binary::And, x, pairs);
    Value quarters = shifted(x, 2);
    Value high_pairs = of(Binary::And, quarters, pairs);
    x = of(Binary::Add, low_pairs, high_pairs);
    Value nibbles = shifted(x, 4);
    Value summed = of(Binary::Add, x, nibbles);
    x = of(Binary::And, summed, repeated(0x0f0f0f0f0f0f0f0f));
    uint64_t top = 56;
    if (t == vir::Type::I32)
        top = 24;
    Value bytes = of(Binary::Mul, x, repeated(0x0101010101010101));
    return shifted(bytes, top);
}

/* the leading (Clz) or trailing (Ctz) zeros of an i64, 64 of zero.  x86-64's
   bsr and bsf leave zero undefined: count with one bit set at the far end,
   then add the zero case */
Value Emitter::count_zeros(vir::Op bit, Value y)
{
    if (r.target != vir::Target::X8664linux)
        return b->bits(bit, y);
    uint64_t end = 1;
    if (bit == vir::Op::Ctz)
        end = uint64_t{1} << 63;
    Value counted = b->bits(bit, op(::codegen::gen::Binary::Or, y, word(end)),
                            vir::VirInsnFlagNz);
    Value none =
        b->convert(b->compare(::codegen::gen::Compare::Eq, y, word(0), false),
                   ::codegen::gen::Scalar::U32, ::codegen::gen::Scalar::I64);
    return op(::codegen::gen::Binary::Add, counted, none);
}

/* [ext:clang_builtin_functions] __builtin_cpu_init, _supports and _is: as
   clang, reads of the tables libgcc or compiler-rt fills */
Value Emitter::cpu_builtin(const SemanticNode &n, Name name)
{
    auto call_node = n.as<SemanticNode::Kind::Call>();
    using ::codegen::gen::Binary;
    using ::codegen::gen::Scalar;
    if (name == "cpu_init") {
        Signature none;
        b->call(b->symbol_address(
                    r.unit.cpu_symbol("__cpu_indicator_init", 0).index),
                none, Scalar::Ptr, false);
        return {};
    }
    bool is = name == "cpu_is";
    if ((!is && !(name == "cpu_supports")) || call_node.arguments_count() != 1)
        return refused("a CPU builtin");
    SemanticIndex literal = a.semantics.nodes(call_node.arguments_first())[0];
    while (node(literal).kind == SemanticNode::Kind::Conversion)
        literal = node(literal).as<SemanticNode::Kind::Conversion>().operand();
    std::array<char, 64> text = {};
    cc::AstCpuQuery q;
    if (node(literal).kind != SemanticNode::Kind::StringLiteral ||
        !asm_string(node(literal).at, text.data(), text.size()) ||
        !cc::ast_builder_x86_cpu_query(text.data(), is, &q))
        return refused("a CPU builtin's name");
    if (!q.table[0])
        return b->integer(vir::Type::I32, 0);
    uint32_t words = 3;
    if (!strcmp(q.table, "__cpu_model"))
        words = 4;
    Value at =
        b->offset(b->symbol_address(r.unit.cpu_symbol(q.table, words).index),
                  int64_t{4} * q.word);
    Value word = b->load({.address = at, .scalar = Scalar::U32, .align = 4});
    if (is)
        return b->compare(::codegen::gen::Compare::Eq, word,
                          b->integer(vir::Type::I32, q.value), false);
    word = b->binary(Binary::Shr, word, b->integer(vir::Type::I32, q.value),
                     false, false);
    return b->binary(Binary::And, word, b->integer(vir::Type::I32, 1), false,
                     false);
}

Value Emitter::bit_builtin(const SemanticNode &n, Name name, bool &handled)
{
    auto call_node = n.as<SemanticNode::Kind::Call>();
    NodeList items = a.semantics.nodes(call_node.arguments_first());
    handled = false;
    bool stdc = name.starts_with("stdc_");
    bool counted = name == "clzg" || name == "ctzg";
    bool swap = name == "bswapg" || name == "bswap16";
    bool reverse = name.starts_with("bitreverse");
    bool redundant = name == "clrsb" || name == "clrsbl" || name == "clrsbll";
    bool popcountg = name == "popcountg" && call_node.arguments_count() == 1;
    if (!(stdc || counted || swap || reverse || redundant || popcountg))
        return {};
    Name what = name;
    if (stdc)
        what = name.from(5);
    if (!call_node.arguments_count() || call_node.arguments_count() > 2 ||
        (call_node.arguments_count() == 2 && !counted))
        return {};
    Scalar from = Scalar::U32, to = Scalar::U32;
    /* [ext:clang_bit_int] std::bitset's popcountg of an integer converted
       to unsigned _BitInt(N): the operand's low N bits */
    if (popcountg && record(node(items[0]).type).kind == Type::Kind::BitInt) {
        const SemanticNode &converted = node(items[0]);
        uint64_t bits = record(converted.type).bound;
        /* (through conversions to that one type alone: another width or
           signedness would truncate or extend on the way, and a _BitInt
           object is no conversion) */
        SemanticIndex operand = items[0];
        while (record(node(operand).type).kind == Type::Kind::BitInt) {
            if (node(operand).kind != SemanticNode::Kind::Conversion ||
                !node(operand).as<SemanticNode::Kind::Conversion>().operand() ||
                node(operand).type.unqualified() !=
                    converted.type.unqualified())
                return {};
            operand =
                node(operand).as<SemanticNode::Kind::Conversion>().operand();
        }
        if (bits > 64 || !scalar_of(node(operand).type, from) ||
            !scalar_of(n.type, to) || ::codegen::gen::scalar_is_float(from) ||
            ::codegen::gen::scalar_size(from) * 8 < bits)
            return {};
        handled = true;
        Value v = value(operand);
        if (!v)
            return {};
        Value low = op(Binary::And, b->convert(v, from, Scalar::I64),
                       word(~uint64_t{0} >> (64 - bits)));
        return b->convert(population(low), Scalar::I64, to);
    }
    if (!scalar_of(node(items[0]).type, from) || !scalar_of(n.type, to) ||
        ::codegen::gen::scalar_is_float(from) || from == Scalar::Ptr ||
        from == Scalar::Bool)
        return {};
    handled = true;
    Value v = value(items[0]);
    if (!v)
        return {};
    Value fallback;
    if (call_node.arguments_count() == 2) {
        fallback = value(items[1]);
        if (!fallback)
            return {};
    }
    return bit_operation(name, what, v, fallback, call_node.arguments_count(),
                         from, to);
}

/* the bit builtin what (name before any stdc_ prefix is cut) of the value v
   of type from, as type to; fallback: clzg's and ctzg's second operand
   when count is 2 */
Value Emitter::bit_operation(Name name, Name what, Value v, Value fallback,
                             uint32_t count, Scalar from, Scalar to)
{
    using ::codegen::gen::Binary;
    using ::codegen::gen::Compare;
    using ::codegen::gen::Scalar;
    bool swap = name == "bswapg" || name == "bswap16";
    bool reverse = name.starts_with("bitreverse");
    bool redundant = name == "clrsb" || name == "clrsbl" || name == "clrsbll";
    uint32_t width = ::codegen::gen::scalar_size(from) * 8;
    uint64_t mask = ~uint64_t{0} >> (64 - width);
    Value x = op(Binary::And, b->convert(v, from, Scalar::I64), word(mask));
    Value zero = word(0), one = word(1);
    auto wide = [&](Value flag) {
        return b->convert(flag, Scalar::U32, Scalar::I64);
    };
    auto is_zero = [&](Value y) {
        return wide(b->compare(Compare::Eq, y, zero, false));
    };
    /* y, or other if condition (0 or 1) */
    auto unless = [&](Value condition, Value y, Value other) {
        Value m = op(Binary::Sub, zero, condition);
        Value flipped = op(Binary::Xor, m, word(~uint64_t{0}));
        Value first_operand_12239 = op(Binary::And, y, flipped);
        Value second_operand_12239 = op(Binary::And, other, m);
        return op(Binary::Or, first_operand_12239, second_operand_12239);
    };
    auto leading = [&](Value y) {
        return op(Binary::Sub, count_zeros(vir::Op::Clz, y), word(64 - width));
    };
    auto trailing = [&](Value y) {
        if (width < 64)
            y = op(Binary::Or, y, word(uint64_t{1} << width));
        return count_zeros(vir::Op::Ctz, y);
    };
    auto after = [&](Value y, Value counted_zeros) {
        auto first_operand_12310 = is_zero(y);
        auto second_operand_12310 = op(Binary::Add, counted_zeros, one);
        return unless(first_operand_12310, second_operand_12310, zero);
    };
    Value inverted = op(Binary::Xor, x, word(mask));
    Value made;
    if (swap || reverse) {
        made = x;
        if (reverse) {
            /* neighbouring bits, pairs and nibbles swapped, then bytes */
            const std::array<uint64_t, 3> groups = {
                0x5555555555555555, 0x3333333333333333, 0x0f0f0f0f0f0f0f0f};
            uint32_t shift = 1;
            for (uint64_t group : groups) {
                Value high = op(Binary::And, op(Binary::Shr, made, word(shift)),
                                word(group));
                Value low = op(Binary::Shl, op(Binary::And, made, word(group)),
                               word(shift));
                made = op(Binary::Or, high, low);
                shift *= 2;
            }
        }
        made = op(Binary::Shr, b->bits(vir::Op::Bswap, made), word(64 - width));
    } else if (redundant) {
        /* (the operand's width sign-extended, whatever its signedness) */
        Value s = b->binary(Binary::Shr, op(Binary::Shl, x, word(64 - width)),
                            word(64 - width), true, false);
        Value sign = b->binary(Binary::Shr, s, word(63), true, false);
        Value folded = op(Binary::And, op(Binary::Xor, s, sign), word(mask));
        made = op(Binary::Sub, leading(folded), one);
    } else if (what == "clzg" || what == "leading_zeros") {
        made = leading(x);
    } else if (what == "ctzg" || what == "trailing_zeros") {
        made = trailing(x);
    } else if (what == "leading_ones") {
        made = leading(inverted);
    } else if (what == "trailing_ones") {
        made = trailing(inverted);
    } else if (what == "first_leading_one") {
        made = after(x, leading(x));
    } else if (what == "first_leading_zero") {
        made = after(inverted, leading(inverted));
    } else if (what == "first_trailing_one") {
        made = after(x, trailing(x));
    } else if (what == "first_trailing_zero") {
        made = after(inverted, trailing(inverted));
    } else if (what == "count_ones" || what == "popcountg") {
        made = population(x);
    } else if (what == "count_zeros") {
        made = population(inverted);
    } else if (what == "bit_width") {
        made = op(Binary::Sub, word(width), leading(x));
    } else if (what == "has_single_bit") {
        made = wide(b->compare(Compare::Eq, population(x), one, false));
    } else if (what == "bit_ceil") {
        /* (shifted twice: past the width is 0) */
        Value below = op(Binary::Sub, x, one);
        Value less = op(Binary::Or, below, one);
        Value counted = count_zeros(vir::Op::Clz, less);
        Value top = op(Binary::Sub, word(63), counted);
        Value power = op(Binary::Shl, one, top);
        Value next = op(Binary::Shl, power, one);
        made = unless(wide(b->compare(Compare::Le, x, one, false)), next, one);
    } else if (what == "bit_floor") {
        Value counted = count_zeros(vir::Op::Clz, x);
        Value from_top = op(Binary::Sub, word(63), counted);
        Value top = op(Binary::And, from_top, word(63));
        auto first_operand_12375 = is_zero(x);
        auto second_operand_12375 = op(Binary::Shl, one, top);
        made = unless(first_operand_12375, second_operand_12375, zero);
    } else {
        return refused("a bit builtin");
    }
    if (count == 2)
        made = unless(is_zero(x), made, b->convert(fallback, to, Scalar::I64));
    return b->convert(made, Scalar::I64, to);
}

/* [ext:gnu_va_arg] the address of the list an expression designates: the
   object of AAPCS64's structure or x86-64's array, or the pointer to the
   latter's element that a parameter or an argument is */
Value Emitter::va_list_address(SemanticIndex index)
{
    const SemanticNode &n = node(index);
    if (n.kind == SemanticNode::Kind::Conversion &&
        n.conversion() == ConversionKind::LvalueToRvalue &&
        (va_list_record(n.type) || apple_va_list(n.type) ||
         (r.windows && record(n.type).kind == Type::Kind::Pointer)))
        return va_list_address(
            n.as<SemanticNode::Kind::Conversion>().operand());
    if (n.category == ValueCategory::Prvalue)
        return value(index);
    Address x;
    if (!address_of(index, x))
        return {};
    /* (Windows x64's list is a char *, the object itself) */
    if (record(n.type).kind == Type::Kind::Pointer && !r.windows)
        return b->load({.address = x.at, .scalar = Scalar::Ptr, .align = 8});
    return x.at;
}

bool Emitter::va_argument(const SemanticNode &n, Address &x)
{
    auto va_arg_node = n.as<SemanticNode::Kind::VaArg>();
    Argument as;
    if (!argument_of(n.type, false, as) || as.indirect)
        return refuse("a va_arg of this type");
    Passing p = as.passing;
    if (!as.aggregate) {
        p = {};
        p.kind = Passing::Kind::Registers;
        p.pieces = 1;
        p.size = ::codegen::gen::scalar_size(as.scalar);
        p.align = static_cast<uint32_t>(p.size);
        p.classes[0] = vir::VirClassInt;
        if (as.scalar == Scalar::F32)
            p.classes[0] = vir::VirClassF32;
        else if (as.scalar == Scalar::F64)
            p.classes[0] = vir::VirClassF64;
    }
    Value list = va_list_address(va_arg_node.list());
    if (!list)
        return false;
    Value at = b->next_argument(list, p);
    if (!at)
        return refuse("a va_arg on this target");
    /* (the lists hand out whole words) */
    x = {.at = at, .align = std::min(p.align, 8U)};
    return true;
}

/* [ext:clang_atomic] what builtin()'s own cases leave: the initialization,
   the compare-exchange and atomics of floating types; every access
   sequentially consistent */
QualifiedType Emitter::atomic_held(SemanticIndex pointer) const
{
    QualifiedType t = node(pointer).type;
    if (record(t).kind != Type::Kind::Pointer)
        return {};
    QualifiedType held = record(t).operand;
    if (record(held).kind == Type::Kind::Atomic)
        return record(held).operand;
    return held;
}

/* the unsigned integer an atomic access of size bytes is made as */
static ::codegen::gen::Scalar atomic_scalar(uint32_t size)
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

Value Emitter::atomic_operand(SemanticIndex item, Scalar to)
{
    Scalar from = to;
    if (!scalar_of(node(item).type, from))
        return refused("an atomic operand of another width");
    Value v = value(item);
    /* [conv.bool]: not the low byte of an integer */
    if (v && from != to && to == Scalar::Bool)
        return truth(v, from);
    if (v && from != to)
        return b->convert(v, from, to);
    return v;
}

Value Emitter::atomic_bits(SemanticIndex item, QualifiedType held,
                           uint32_t size)
{
    Scalar s = Scalar::I64;
    if (in_memory(held)) {
        Value at = b->slot(size, size);
        if (!initialize({.at = at, .align = size}, held, item))
            return {};
        return b->load(
            {.address = at, .scalar = atomic_scalar(size), .align = size});
    }
    if (!scalar_of(held, s))
        return refused("an atomic operand of another width");
    Value v = atomic_operand(item, s);
    if (!v)
        return {};
    if (s == Scalar::Ptr)
        return b->difference(v, b->integer(vir::Type::Ptr, 0));
    if (::codegen::gen::scalar_is_float(s))
        return b->bitcast(v, ::codegen::gen::scalar_type(atomic_scalar(size)));
    if (s == Scalar::Bool)
        return b->convert(v, s, Scalar::U8);
    return v;
}

Value Emitter::atomic_builtin(const SemanticNode &n, Name name,
                              Optional<const Address &> into, bool &handled)
{
    auto call_node = n.as<SemanticNode::Kind::Call>();
    NodeList items = a.semantics.nodes(call_node.arguments_first());
    handled = false;
    bool c11 = name.starts_with("__c11_atomic_");
    if (!c11 && !name.starts_with("__atomic_"))
        return {};
    Name what = name.from(9);
    if (c11)
        what = name.from(13);
    bool initialization =
        c11 && what == "init" && call_node.arguments_count() == 2;
    bool exchange_if_c11 =
        c11 && call_node.arguments_count() == 5 &&
        (what == "compare_exchange_strong" || what == "compare_exchange_weak");
    bool exchange_if_n = !c11 && call_node.arguments_count() == 6 &&
                         what == "compare_exchange_n";
    bool exchange_if_at =
        !c11 && call_node.arguments_count() == 6 && what == "compare_exchange";
    bool exchange_if = exchange_if_c11 || exchange_if_n || exchange_if_at;
    bool load = (c11 && what == "load" && call_node.arguments_count() == 2) ||
                (!c11 && what == "load_n" && call_node.arguments_count() == 2);
    bool store =
        (c11 && what == "store" && call_node.arguments_count() == 3) ||
        (!c11 && what == "store_n" && call_node.arguments_count() == 3);
    bool swap =
        (c11 && what == "exchange" && call_node.arguments_count() == 3) ||
        (!c11 && what == "exchange_n" && call_node.arguments_count() == 3);
    /* GNU's: the values through pointers */
    bool load_at = !c11 && what == "load" && call_node.arguments_count() == 3;
    bool store_at = !c11 && what == "store" && call_node.arguments_count() == 3;
    bool swap_at =
        !c11 && what == "exchange" && call_node.arguments_count() == 4;
    bool before_add = what == "fetch_add" && call_node.arguments_count() == 3;
    bool before_subtract =
        what == "fetch_sub" && call_node.arguments_count() == 3;
    bool after_add =
        !c11 && what == "add_fetch" && call_node.arguments_count() == 3;
    bool after_subtract =
        !c11 && what == "sub_fetch" && call_node.arguments_count() == 3;
    bool add = before_add || after_add;
    bool subtract = before_subtract || after_subtract;
    /* and, or, xor and nand: the operator, and whether the value before is
       the result */
    Binary bit = Binary::And;
    bool nand = what == "fetch_nand" || (!c11 && what == "nand_fetch");
    bool bits_before = false, bits = nand;
    if (nand)
        bits_before = what == "fetch_nand";
    struct Bitwise {
        const char *before, *after;
        Binary op;
    };
    static constexpr std::array<Bitwise, 3> bitwise = {
        {{.before = "fetch_and", .after = "and_fetch", .op = Binary::And},
         {.before = "fetch_or", .after = "or_fetch", .op = Binary::Or},
         {.before = "fetch_xor", .after = "xor_fetch", .op = Binary::Xor}}};
    for (const auto &x : bitwise)
        if (what == x.before || (!c11 && what == x.after)) {
            bits = true;
            bits_before = what == x.before;
            bit = x.op;
        }
    bits = bits && call_node.arguments_count() == 3;
    if (!(initialization || exchange_if || load || store || swap || load_at ||
          store_at || swap_at || add || subtract || bits))
        return {};
    QualifiedType held = atomic_held(items[0]);
    if (!held.unqualified())
        return {};
    Scalar s = Scalar::I64;
    bool object = in_memory(held);
    if (!object && !scalar_of(held, s))
        return {};
    bool pointer = !object && s == Scalar::Ptr;
    /* (builtin() has some of the integer additions) */
    if ((add || subtract) && !pointer &&
        (object || s == Scalar::Bool || ::codegen::gen::scalar_is_float(s)))
        return {};
    uint64_t bytes = a.size_of_type(held);
    if (bits && (object || pointer || s == Scalar::Bool ||
                 ::codegen::gen::scalar_is_float(s)))
        return {};
    /* (clang calls libatomic for other sizes and for an object less
       aligned than its size) */
    if ((bytes != 1 && bytes != 2 && bytes != 4 && bytes != 8) ||
        (record(record(node(items[0]).type).operand).kind !=
             Type::Kind::Atomic &&
         align_of(held) < bytes))
        return {};
    auto size = static_cast<uint32_t>(bytes);
    handled = true;
    auto op_at = [&](Value x, Value y) {
        return b->binary(Binary::Add, x, y, false, false);
    };
    Value at = value(items[0]);
    if (!at)
        return {};
    Scalar same_size = atomic_scalar(size);
    Place raw = {.address = at, .scalar = same_size, .align = size};
    auto through = [&](Value pointer_value) {
        return Place{
            .address = pointer_value, .scalar = same_size, .align = size};
    };
    Value null = b->integer(vir::Type::Ptr, 0);
    /* (SPEC-vir.md: a narrow atomic gives its bytes zero-extended) */
    auto narrowed = [&](Value v) {
        if (size >= 4)
            return v;
        return b->convert(v, Scalar::I32, same_size);
    };
    /* the bits read, as the held type: a class at into or a temporary */
    auto value_of = [&](Value v) -> Value {
        if (object) {
            Address x;
            if (into)
                x = *into;
            else
                x = temporary_object(held);
            b->store(through(x.at), narrowed(v));
            return x.at;
        }
        if (pointer)
            return b->offset(null, v);
        if (::codegen::gen::scalar_is_float(s))
            return b->bitcast(v, ::codegen::gen::scalar_type(s));
        if (size >= 4)
            return v;
        return b->convert(v, Scalar::I32, s);
    };
    if (add || subtract) {
        Scalar by = Scalar::I64;
        if (!scalar_of(node(items[1]).type, by))
            return refused("an atomic operand of another width");
        Value amount = value(items[1]);
        if (!amount || !discard(items[2]))
            return {};
        amount = b->convert(amount, by, Scalar::I64);
        /* (__c11 counts a pointer's objects, GNU's bytes) */
        if (c11 && pointer)
            amount = op(Binary::Mul, amount,
                        word(a.size_of_type(record(held).operand)));
        if (subtract)
            amount = op(Binary::Sub, word(0), amount);
        Value delta = amount;
        if (size < 8)
            delta = b->convert(amount, Scalar::I64, same_size);
        Value old = b->atomic_add(raw, delta);
        if (before_add || before_subtract)
            return value_of(old);
        return value_of(op_at(old, delta));
    }
    if (bits) {
        Scalar by = Scalar::I64;
        if (!scalar_of(node(items[1]).type, by))
            return refused("an atomic operand of another width");
        Value operand = value(items[1]);
        if (!operand || !discard(items[2]))
            return {};
        operand = b->convert(operand, by, same_size);
        /* a compare and swap until no other write came between */
        Place held_old = {
            .address = b->slot(size, size), .scalar = same_size, .align = size};
        b->store(held_old, narrowed(b->atomic_load(raw)));
        Label again = b->label(), done = b->label();
        b->branch(again);
        b->place(again);
        Value old = b->load(held_old);
        if (size < 4)
            old = b->convert(old, same_size, Scalar::U32);
        vir::Type word_type = vir::Type::I32;
        if (size == 8)
            word_type = vir::Type::I64;
        Value made = b->binary(bit, old, operand, false, false);
        if (nand)
            made = b->binary(Binary::Xor, made, b->integer(word_type, -1),
                             false, false);
        Value seen = b->atomic_compare_exchange(raw, old, narrowed(made));
        b->store(held_old, narrowed(seen));
        b->branch_if(b->compare(Compare::Eq, seen, old, false), done, again);
        b->place(done);
        if (bits_before)
            return value_of(old);
        return value_of(made);
    }
    Value expected_at, desired, result_at;
    uint32_t orders = 1;
    if (exchange_if) {
        expected_at = value(items[1]);
        if (!expected_at)
            return {};
        if (exchange_if_at) {
            Value from = value(items[2]);
            if (!from)
                return {};
            desired = b->load(through(from));
        } else {
            desired = atomic_bits(items[2], held, size);
        }
        orders = 3;
    } else if (load_at) {
        result_at = value(items[1]);
        orders = 2;
    } else if (store_at || swap_at) {
        Value from = value(items[1]);
        if (!from)
            return {};
        desired = b->load(through(from));
        orders = 2;
        if (swap_at) {
            result_at = value(items[2]);
            orders = 3;
        }
    } else if (!load) {
        desired = atomic_bits(items[1], held, size);
        orders = 2;
    }
    if (*why)
        return {};
    /* the memory orders and weak are evaluated */
    for (uint32_t i = orders; i < call_node.arguments_count(); i++)
        if (!discard(items[i]))
            return {};
    if (initialization) {
        b->store(raw, desired);
        return {};
    }
    if (load)
        return value_of(b->atomic_load(raw));
    if (load_at) {
        b->store(through(result_at), narrowed(b->atomic_load(raw)));
        return {};
    }
    if (store || store_at) {
        b->atomic_store(raw, desired);
        return {};
    }
    if (swap)
        return value_of(b->atomic_exchange(raw, desired));
    if (swap_at) {
        b->store(through(result_at),
                 narrowed(b->atomic_exchange(raw, desired)));
        return {};
    }
    Value expected = b->load(through(expected_at));
    Value old = b->atomic_compare_exchange(raw, expected, desired);
    Value seen = expected;
    if (size < 4)
        seen = b->convert(expected, same_size, Scalar::U32);
    Value same = b->compare(Compare::Eq, old, seen, false);
    /* the old value written to expected on failure alone */
    Label failed = b->label(), done = b->label();
    b->branch_if(same, done, failed);
    b->place(failed);
    b->store(through(expected_at), narrowed(old));
    b->branch(done);
    b->place(done);
    return same;
}

/* the larger or smaller of the word at p and operand (4 or 8 bytes) stored by
   a compare and swap, repeated until no other write came between; the value
   before is the result */
Value Emitter::atomic_extremum(const Place &p, Value operand, bool larger,
                               Scalar held, Value &stored)
{
    uint32_t size = ::codegen::gen::scalar_size(p.scalar);
    const bool is_signed = ::codegen::gen::scalar_is_signed(held);
    /* (a byte or halfword is held unsigned in memory: the compare reads it
       as the type the operand has) */
    const bool narrow = size < 4;
    Place held_old = {
        .address = b->slot(size, size), .scalar = p.scalar, .align = size};
    Place chosen = {
        .address = b->slot(size, size), .scalar = p.scalar, .align = size};
    b->store(held_old, b->atomic_load(p));
    Label again = b->label(), replace = b->label(), join = b->label(),
          done = b->label();
    b->branch(again);
    b->place(again);
    Value old = b->load(held_old);
    b->store(chosen, old);
    Value seen = old;
    if (narrow)
        seen = b->convert(old, p.scalar, held);
    Compare order = Compare::Lt;
    if (larger)
        order = Compare::Gt;
    b->branch_if(b->compare(order, operand, seen, is_signed), replace, join);
    b->place(replace);
    b->store(chosen, operand);
    b->branch(join);
    b->place(join);
    Value seen_now = b->atomic_compare_exchange(p, old, b->load(chosen));
    b->store(held_old, seen_now);
    b->branch_if(b->compare(Compare::Eq, seen_now, old, false), done, again);
    b->place(done);
    stored = b->load(chosen);
    if (narrow) {
        stored = b->convert(stored, p.scalar, held);
        return seen;
    }
    return old;
}

/* [ext:gnu_library_builtins] the legacy atomics of integers and pointers, all
   full barriers */
Value Emitter::sync_builtin(const SemanticNode &n, Name name, bool &handled)
{
    auto call_node = n.as<SemanticNode::Kind::Call>();
    handled = false;
    /* (x86's fences, MinGW-w64's intrin-impl.h: a full barrier each, as
       the C front end builds them) */
    if ((name == "__builtin_ia32_sfence" || name == "__builtin_ia32_lfence" ||
         name == "__builtin_ia32_mfence") &&
        !call_node.arguments_count()) {
        handled = true;
        b->fence();
        return {};
    }
    if (!name.starts_with("__sync_"))
        return {};
    Name what = name.from(7);
    /* (__sync_fetch_and_add_8: the size is the pointer's pointee's) */
    for (const char *suffix : {"_1", "_2", "_4", "_8", "_16"}) {
        size_t length = strlen(suffix);
        if (what.length > length &&
            !memcmp(what.text + what.length - length, suffix, length)) {
            what.length -= length;
            break;
        }
    }
    NodeList items = a.semantics.nodes(call_node.arguments_first());
    if (what == "synchronize" && !call_node.arguments_count()) {
        handled = true;
        b->fence();
        return {};
    }
    bool add = what == "fetch_and_add" && call_node.arguments_count() == 2;
    bool subtract = what == "fetch_and_sub" && call_node.arguments_count() == 2;
    bool added = what == "add_and_fetch" && call_node.arguments_count() == 2;
    bool subtracted =
        what == "sub_and_fetch" && call_node.arguments_count() == 2;
    bool swap = what == "lock_test_and_set" && call_node.arguments_count() == 2;
    bool release = what == "lock_release" && call_node.arguments_count() == 1;
    bool whether =
        what == "bool_compare_and_swap" && call_node.arguments_count() == 3;
    bool seen =
        what == "val_compare_and_swap" && call_node.arguments_count() == 3;
    /* and, or, xor and nand: the operator, and whether the value before is
       the result */
    struct Bitwise {
        const char *before, *after;
        Binary op;
        bool invert;
    };
    static constexpr std::array<Bitwise, 4> bitwise = {
        {{.before = "fetch_and_and",
          .after = "and_and_fetch",
          .op = Binary::And,
          .invert = false},
         {.before = "fetch_and_or",
          .after = "or_and_fetch",
          .op = Binary::Or,
          .invert = false},
         {.before = "fetch_and_xor",
          .after = "xor_and_fetch",
          .op = Binary::Xor,
          .invert = false},
         {.before = "fetch_and_nand",
          .after = "nand_and_fetch",
          .op = Binary::And,
          .invert = true}}};
    /* min, max (signed) and umin, umax (unsigned): the value before is the
       result; clang's table has no form with the value after */
    bool extremum = false, larger = false, as_unsigned = false;
    if (call_node.arguments_count() == 2) {
        larger = what == "fetch_and_max" || what == "fetch_and_umax";
        as_unsigned = what == "fetch_and_umin" || what == "fetch_and_umax";
        extremum = larger || what == "fetch_and_min" || as_unsigned;
    }
    bool bits = false, bits_before = false, nand = false;
    Binary bit = Binary::And;
    for (const auto &x : bitwise)
        if ((what == x.before || what == x.after) &&
            call_node.arguments_count() == 2) {
            bits = true;
            bits_before = what == x.before;
            bit = x.op;
            nand = x.invert;
        }
    if (!(add || subtract || added || subtracted || swap || release ||
          whether || seen || bits || extremum))
        return {};
    QualifiedType held = atomic_held(items[0]);
    Scalar s = Scalar::I64;
    if (!held.unqualified() || !scalar_of(held, s) || s == Scalar::Ptr ||
        s == Scalar::Bool || ::codegen::gen::scalar_is_float(s))
        return {};
    uint32_t size = ::codegen::gen::scalar_size(s);
    handled = true;
    Value at = value(items[0]);
    if (!at)
        return {};
    Place p = {.address = at, .scalar = atomic_scalar(size), .align = size};
    if (release) {
        b->atomic_store(p,
                        b->integer(::codegen::gen::scalar_type(p.scalar), 0));
        return {};
    }
    Value first = atomic_operand(items[1], s);
    Value second;
    if (first && (whether || seen))
        second = atomic_operand(items[2], s);
    if (!first || ((whether || seen) && !second))
        return {};
    auto extended = [&](Value v) {
        if (size >= 4)
            return v;
        return b->convert(v, Scalar::I32, s);
    };
    if (swap)
        return extended(b->atomic_exchange(p, first));
    if (bits) {
        /* a compare and swap until no other write came between */
        Scalar same_size = atomic_scalar(size);
        Value operand = b->convert(first, s, same_size);
        auto narrowed = [&](Value v) {
            if (size >= 4)
                return v;
            return b->convert(v, Scalar::I32, same_size);
        };
        Place held_old = {
            .address = b->slot(size, size), .scalar = same_size, .align = size};
        b->store(held_old, narrowed(b->atomic_load(p)));
        Label again = b->label(), done = b->label();
        b->branch(again);
        b->place(again);
        Value old = b->load(held_old);
        if (size < 4)
            old = b->convert(old, same_size, Scalar::U32);
        vir::Type word_type = vir::Type::I32;
        if (size == 8)
            word_type = vir::Type::I64;
        Value made = b->binary(bit, old, operand, false, false);
        if (nand)
            made = b->binary(Binary::Xor, made, b->integer(word_type, -1),
                             false, false);
        Value seen_now = b->atomic_compare_exchange(p, old, narrowed(made));
        b->store(held_old, narrowed(seen_now));
        b->branch_if(b->compare(Compare::Eq, seen_now, old, false), done,
                     again);
        b->place(done);
        Value result = made;
        if (bits_before)
            result = old;
        if (size >= 4)
            return result;
        return b->convert(result, Scalar::I32, s);
    }
    if (extremum) {
        if (size < 4) {
            handled = false;
            return {};
        }
        Value unused;
        Scalar compared = s;
        if (as_unsigned)
            compared = atomic_scalar(size);
        return atomic_extremum(p, first, larger, compared, unused);
    }
    if (add || added || subtract || subtracted) {
        Value delta = first;
        if (subtract || subtracted)
            delta = b->negate(first);
        Value old = b->atomic_add(p, delta);
        if (add || subtract)
            return extended(old);
        Value made = b->binary(Binary::Add, old, delta, false, false);
        if (size >= 4)
            return made;
        return b->convert(made, Scalar::I32, s);
    }
    Value old = b->atomic_compare_exchange(p, first, second);
    if (seen)
        return extended(old);
    Value expected = first;
    if (size < 4)
        expected = b->convert(first, s, atomic_scalar(size));
    if (size < 4)
        expected = b->convert(expected, atomic_scalar(size), Scalar::U32);
    return b->compare(Compare::Eq, old, expected, false);
}

/* the one-bit mask of the bits of an object of type t that a scalar, base
   or member holds, at byte base of bits */
bool Emitter::object_bits(QualifiedType t, uint64_t base,
                          OwnedArray<uint8_t> &bits) const
{
    const Type &k = record(t);
    if (k.kind == Type::Kind::Array) {
        uint64_t element = a.size_of_type(k.operand);
        uint64_t size = a.size_of_type(t);
        for (uint64_t at = 0; element && at < size; at += element)
            if (!object_bits(k.operand, base + at, bits))
                return false;
        return true;
    }
    if (k.kind != Type::Kind::ClassType) {
        uint64_t size = a.size_of_type(t);
        /* (x87's long double: ten bytes of its sixteen) */
        if (wide(t) && size == 16 && r.target == vir::Target::X8664linux &&
            k.kind == Type::Kind::Fundamental &&
            k.fundamental == FundamentalType::LongDouble)
            size = 10;
        for (uint64_t i = 0; i < size && base + i < bits.size(); i++)
            bits[base + i] = 0xff;
        return true;
    }
    const Entity &c = a.entity_table[k.entity];
    if (c.details().virtual_base_count)
        return false;
    /* [abi:vtable]: a dynamic class's first word is its virtual table
       pointer */
    if (a.class_of(k.entity).polymorphic())
        for (uint64_t i = 0; i < 8 && base + i < bits.size(); i++)
            bits[base + i] = 0xff;
    for (sema::Base bi : a.bases_of(c)) {
        const Entity &base_class = a.entity_table[bi];
        if (!object_bits(base_class.type, base + base_class.details().offset,
                         bits))
            return false;
    }
    for (sema::Field m : a.members_of(c)) {
        const Entity &member = a.entity_table[m];
        if (member.base_subobject)
            continue;
        if (member.bit_field) {
            uint64_t first = base * 8 + member.details().bit_offset;
            if (!member.name)
                continue;
            for (uint64_t i = first; i < first + member.details().bit_width;
                 i++)
                bits[i / 8] = static_cast<uint8_t>(bits[i / 8] | 1U << (i % 8));
            continue;
        }
        if (!object_bits(member.type, base + member.details().offset, bits))
            return false;
    }
    return true;
}

/* [ext:clang_builtin_functions] the bits no base or member holds, zeroed */
Value Emitter::clear_padding(const SemanticNode &n)
{
    auto call_node = n.as<SemanticNode::Kind::Call>();
    SemanticIndex item = a.semantics.nodes(call_node.arguments_first())[0];
    QualifiedType pointee = record(node(item).type).operand;
    uint64_t size = a.size_of_type(pointee);
    OwnedArray<uint8_t> bits;
    bits.resize(static_cast<size_t>(size));
    for (uint8_t &byte : bits)
        byte = 0;
    if (!object_bits(pointee, 0, bits))
        return refused("the padding of a class with virtual bases");
    Value at = value(item);
    if (!at)
        return {};
    for (uint64_t i = 0; i < size; i++) {
        if (bits[i] == 0xff)
            continue;
        Place p = {.address = b->offset(at, static_cast<int64_t>(i)),
                   .scalar = Scalar::U8,
                   .align = 1};
        Value made = b->integer(vir::Type::I32, 0);
        if (bits[i])
            made = b->binary(Binary::And, b->load(p),
                             b->integer(vir::Type::I32, bits[i]), false, false);
        b->store(p, made);
    }
    return {};
}

/* [ext:clang_builtin_functions] NaNs, and the classifications that need
   more than a comparison */
Value Emitter::floating_builtin(const SemanticNode &n, Name name, bool &handled)
{
    auto call_node = n.as<SemanticNode::Kind::Call>();
    NodeList items = a.semantics.nodes(call_node.arguments_first());
    handled = false;
    /* (nanl and nansl give a scalar only where long double is double) */
    bool quiet = name == "nan" || name == "nanf" || name == "nanl";
    bool signaling = name == "nans" || name == "nansf" || name == "nansl";
    Scalar to = Scalar::I32;
    if ((quiet || signaling) && call_node.arguments_count() == 1 &&
        scalar_of(n.type, to) && ::codegen::gen::scalar_is_float(to)) {
        if (n.evaluation == Constness::Constant)
            return {};
        bool single = to == Scalar::F32;
        int fraction = 52;
        if (single)
            fraction = 23;
        common::F128U q = 0;
        if (nan_literal(items[0], fraction, signaling, q)) {
            handled = true;
            /* (the bits, not a conversion, which would quiet it) */
            uint64_t payload = static_cast<uint64_t>(q >> (112 - fraction)) &
                               ((uint64_t{1} << fraction) - 1);
            if (single)
                return b->bitcast(
                    b->integer(vir::Type::I32,
                               static_cast<int64_t>(0x7f800000U | payload)),
                    vir::Type::F32);
            return b->bitcast(
                b->integer(vir::Type::I64,
                           static_cast<int64_t>(0x7ff0000000000000 | payload)),
                vir::Type::F64);
        }
        /* (any other string is the library's to read) */
        handled = true;
        SymbolIndex symbol = r.unit.nan_symbol(single);
        if (signaling) {
            /* (libm's nans and nansf read the string) */
            symbol = r.unit.cpu_symbol("nans", 0);
            if (single)
                symbol = r.unit.cpu_symbol("nansf", 0);
        }
        if (!symbol)
            return refused("no nan");
        Value from = value(items[0]);
        if (!from)
            return {};
        Signature call;
        call.result(to);
        call.parameter(Scalar::Ptr);
        return b->call(b->symbol_address(symbol.index), call, &from, 1, to,
                       true);
    }
    if (name == "issignaling" && call_node.arguments_count() == 1)
        return signaling_test(n, handled);
    bool sign = name == "isinf_sign" && call_node.arguments_count() == 1;
    bool classify = name == "fpclassify" && call_node.arguments_count() == 6;
    if (!sign && !classify)
        return {};
    SemanticIndex operand = items[call_node.arguments_count() - 1];
    Scalar from = Scalar::F64;
    if (!scalar_of(node(operand).type, from) ||
        !::codegen::gen::scalar_is_float(from) || !scalar_of(n.type, to))
        return {};
    handled = true;
    /* fpclassify's answers (nan, infinite, normal, subnormal, zero) are
       evaluated first, all of them */
    std::array<Value, 5> answers;
    for (uint32_t i = 0; classify && i < 5; i++) {
        answers[i] = value(items[i]);
        if (!answers[i])
            return {};
    }
    Value v = value(operand);
    if (!v)
        return {};
    vir::Type t = ::codegen::gen::scalar_type(from);
    Value high = b->floating(t, positive_infinity);
    Value low = b->floating(t, -positive_infinity);
    if (sign) {
        Value at_high = b->compare(Compare::Eq, v, high, false);
        Value at_low = b->compare(Compare::Eq, v, low, false);
        return b->convert(b->binary(Binary::Sub, at_high, at_low, false, false),
                          Scalar::I32, to);
    }
    double least = std::numeric_limits<double>::min();
    if (from == Scalar::F32)
        least = std::numeric_limits<float>::min();
    Value zero = b->floating(t, 0);
    Value result = b->slot(4, 4);
    Place place = {.address = result, .scalar = to, .align = 4};
    Label done = b->label();
    auto answer = [&](uint32_t i) {
        b->store(place, answers[i]);
        b->branch(done);
    };
    auto unless_so = [&](Value test, uint32_t i) {
        Label taken = b->label(), next = b->label();
        b->branch_if(test, taken, next);
        b->place(taken);
        answer(i);
        b->place(next);
    };
    unless_so(b->compare(Compare::Eq, v, zero, false), 4);
    unless_so(b->compare(Compare::Ne, v, v, false), 0);
    Value at_high = b->compare(Compare::Eq, v, high, false);
    Value at_low = b->compare(Compare::Eq, v, low, false);
    unless_so(op(Binary::Or, at_high, at_low), 1);
    Value above_least =
        b->compare(Compare::Ge, v, b->floating(t, least), false);
    Value below_least =
        b->compare(Compare::Le, v, b->floating(t, -least), false);
    unless_so(op(Binary::Or, above_least, below_least), 2);
    answer(3);
    b->place(done);
    return b->load(place);
}

/* [ext:clang_builtin_functions] __builtin_issignaling of a float, double or
   long double, from its bits: a NaN whose quiet bit is clear */
Value Emitter::signaling_test(const SemanticNode &n, bool &handled)
{
    auto call_node = n.as<SemanticNode::Kind::Call>();
    handled = false;
    SemanticIndex item = a.semantics.nodes(call_node.arguments_first())[0];
    Wide w = wide_kind(node(item).type);
    Scalar from = Scalar::I32, to = Scalar::I32;
    bool quad = w == Wide::Quad || w == Wide::X87;
    if (!scalar_of(n.type, to) ||
        (!quad && (!scalar_of(node(item).type, from) ||
                   (from != Scalar::F32 && from != Scalar::F64))))
        return {};
    handled = true;
    Value test;
    if (quad) {
        Address x;
        if (!wide_operand(item, x))
            return {};
        Value low = word_at(x, 0), high = word_at(x, 1);
        if (w == Wide::X87) {
            /* the exponent all ones, the integer bit set, the quiet bit
               clear and a payload */
            Value exponent =
                b->compare(Compare::Eq, op(Binary::And, high, word(0x7fff)),
                           word(0x7fff), false);
            Value payload = op(Binary::Sub, low, word(0x8000000000000001));
            test = op(Binary::And, exponent,
                      b->compare(Compare::Lt, payload, word(0x3fffffffffffffff),
                                 false));
        } else {
            Value rest =
                b->convert(b->compare(Compare::Ne, low, word(0), false),
                           Scalar::I32, Scalar::U64);
            Value bits =
                op(Binary::Or, op(Binary::And, high, word(~uint64_t{0} >> 1)),
                   rest);
            test = b->compare(Compare::Lt,
                              op(Binary::Sub, bits, word(0x7fff000000000001)),
                              word(0x00007fffffffffff), false);
        }
    } else {
        Value v = value(item);
        if (!v)
            return {};
        vir::Type t = vir::Type::I64;
        uint64_t magnitude = ~uint64_t{0} >> 1, first = 0x7ff0000000000001;
        uint64_t count = 0x0007ffffffffffff;
        if (from == Scalar::F32) {
            t = vir::Type::I32;
            magnitude = 0x7fffffff;
            first = 0x7f800001;
            count = 0x003fffff;
        }
        auto of = [&](uint64_t c) {
            return b->integer(t, static_cast<int64_t>(c));
        };
        auto first_operand_13189 = b->bitcast(v, t);
        auto second_operand_13189 = of(magnitude);
        Value bits = op(Binary::And, first_operand_13189, second_operand_13189);
        test = b->compare(Compare::Lt, op(Binary::Sub, bits, of(first)),
                          of(count), false);
    }
    return b->convert(test, Scalar::I32, to);
}

/* [ext:gnu_library_builtins] a classification of a long double, from its
   bits */
Value Emitter::wide_class_test(const SemanticNode &n, WideClass test_for,
                               bool &handled)
{
    auto call_node = n.as<SemanticNode::Kind::Call>();
    handled = false;
    SemanticIndex item = a.semantics.nodes(call_node.arguments_first())[0];
    Wide w = wide_kind(node(item).type);
    Scalar to = Scalar::I32;
    if ((w != Wide::Quad && w != Wide::X87) || !scalar_of(n.type, to))
        return {};
    handled = true;
    Address x;
    if (!wide_operand(item, x))
        return {};
    Value low = word_at(x, 0), high = word_at(x, 1);
    uint64_t exponent = 0x7fff000000000000, magnitude = ~uint64_t{0} >> 1;
    uint64_t sign = uint64_t{1} << 63;
    if (w == Wide::X87) {
        exponent = magnitude = 0x7fff;
        sign = 0x8000;
    }
    auto is = [&](Compare c, Value v, uint64_t with) {
        return b->compare(c, v, word(with), false);
    };
    Value rest = op(Binary::Or, low, op(Binary::And, high, word(magnitude)));
    Value top = op(Binary::And, high, word(exponent));
    Value all_ones = is(Compare::Eq, top, exponent);
    /* the fraction's bits (x87: without the integer bit it keeps) */
    Value fraction =
        op(Binary::Or, low, op(Binary::And, high, word(0x0000ffffffffffff)));
    if (w == Wide::X87)
        fraction = op(Binary::Shl, low, word(1));
    Value test;
    switch (test_for) {
    case WideClass::Zero:
        test = is(Compare::Eq, rest, 0);
        break;
    case WideClass::Subnormal: {
        Value no_exponent = is(Compare::Eq, top, 0);
        Value some_bits = is(Compare::Ne, rest, 0);
        test = op(Binary::And, no_exponent, some_bits);
        /* (x87: a subnormal's integer bit is 0) */
        if (w == Wide::X87)
            test = op(Binary::And, test,
                      b->compare(Compare::Ge, low, word(0), true));
        break;
    }
    case WideClass::Normal: {
        Value some_exponent = is(Compare::Ne, top, 0);
        Value not_all_ones = is(Compare::Ne, top, exponent);
        test = op(Binary::And, some_exponent, not_all_ones);
        break;
    }
    case WideClass::Nan: {
        Value some_fraction = is(Compare::Ne, fraction, 0);
        test = op(Binary::And, all_ones, some_fraction);
        break;
    }
    case WideClass::Infinite: {
        Value no_fraction = is(Compare::Eq, fraction, 0);
        test = op(Binary::And, all_ones, no_fraction);
        break;
    }
    case WideClass::Finite:
        test = is(Compare::Ne, top, exponent);
        break;
    case WideClass::Negative:
        test = is(Compare::Ne, op(Binary::And, high, word(sign)), 0);
        break;
    }
    return b->convert(test, Scalar::I32, to);
}

/* __builtin_clzg, _ctzg and _popcountg of an __int128 */
Value Emitter::wide_count(const SemanticNode &n, Name name, bool &handled)
{
    auto call_node = n.as<SemanticNode::Kind::Call>();
    handled = false;
    NodeList items = a.semantics.nodes(call_node.arguments_first());
    bool leading = name == "clzg", trailing = name == "ctzg";
    if (!(leading || trailing || name == "popcountg") ||
        !call_node.arguments_count() ||
        !is_int128(wide_kind(node(items[0]).type)))
        return {};
    Scalar to = Scalar::I32;
    if (!scalar_of(n.type, to))
        return {};
    handled = true;
    Address x;
    if (!wide_operand(items[0], x))
        return {};
    Value low = word_at(x, 0), high = word_at(x, 1);
    Value made;
    if (!leading && !trailing) {
        Value first_operand_13220 = population(low);
        Value second_operand_13220 = population(high);
        made = op(Binary::Add, first_operand_13220, second_operand_13220);
    } else {
        Value first = low, second = high;
        vir::Op bit = vir::Op::Ctz;
        if (leading) {
            first = high;
            second = low;
            bit = vir::Op::Clz;
        }
        Value none =
            op(Binary::Sub, word(0),
               b->convert(b->compare(Compare::Eq, first, word(0), false),
                          Scalar::U32, Scalar::I64));
        Value counted_first = count_zeros(bit, first);
        Value counted_second = count_zeros(bit, second);
        Value second_part = op(Binary::And, counted_second, none);
        made = op(Binary::Add, counted_first, second_part);
    }
    Value result = b->convert(made, Scalar::I64, to);
    if (call_node.arguments_count() != 2)
        return result;
    /* the second operand is the answer for zero */
    Value place = b->slot(4, 4);
    Place at = {.address = place, .scalar = to, .align = 4};
    Value fallback = value(items[1]);
    if (!fallback)
        return {};
    b->store(at, result);
    Label zero = b->label(), done = b->label();
    b->branch_if(
        b->compare(Compare::Eq, op(Binary::Or, low, high), word(0), false),
        zero, done);
    b->place(zero);
    b->store(at, fallback);
    b->branch(done);
    b->place(done);
    return b->load(at);
}

/* [ext:clang_builtin_functions] the coroutine frame's resume and destroy
   functions are its first two pointers, the resume one null once done, and
   the promise follows them at its own alignment */
Value Emitter::coroutine_builtin(const SemanticNode &n, Name name)
{
    auto call_node = n.as<SemanticNode::Kind::Call>();
    NodeList items = a.semantics.nodes(call_node.arguments_first());
    if (name == "coro_noop") {
        uint32_t frame = 0, function = 0;
        if (!r.unit.noop_coroutine(&frame, &function))
            return refused("a no-operation coroutine");
        return b->symbol_address(frame);
    }
    if (!call_node.arguments_count())
        return refused("a coroutine builtin");
    Value handle = value(items[0]);
    if (!handle)
        return {};
    if (name == "coro_done") {
        Value resume =
            b->load({.address = handle, .scalar = Scalar::Ptr, .align = 8});
        return b->compare(Compare::Eq, resume, b->integer(vir::Type::Ptr, 0),
                          false);
    }
    if (name == "coro_resume" || name == "coro_destroy") {
        Value from = handle;
        if (name == "coro_destroy")
            from = b->offset(handle, 8);
        Value code =
            b->load({.address = from, .scalar = Scalar::Ptr, .align = 8});
        Signature call;
        call.parameter(Scalar::Ptr);
        b->call(code, call, &handle, 1, Scalar::I64, false);
        return {};
    }
    if (name == "coro_promise" && call_node.arguments_count() == 3 &&
        node(items[1]).evaluation == Constness::Constant &&
        node(items[2]).evaluation == Constness::Constant) {
        uint64_t align = node(items[1]).value;
        uint64_t offset = 16;
        common::keep_max(offset, align);
        auto move = static_cast<int64_t>(offset);
        if (node(items[2]).value)
            move = -move;
        return b->offset(handle, move);
    }
    return refused("a coroutine builtin");
}

/* the builtins the C lowering's records answer */
Value Emitter::target_builtin(const SemanticNode &n, Name name, bool &handled)
{
    auto call_node = n.as<SemanticNode::Kind::Call>();
    handled = false;
    if (name == "thread_pointer" && !call_node.arguments_count()) {
        handled = true;
        uint32_t statement = 0;
        if (!r.unit.thread_pointer_asm(&statement))
            return refused("the thread pointer of this target");
        /* one register output, x0 or rax, no inputs or clobbers */
        const std::array<uint32_t, 5> words = {
            1, 0, static_cast<uint32_t>(AsmKind::Register) << 16, 1, 0};
        return b->inline_assembly(statement, words.data(), words.size(),
                                  vir::Type::Ptr);
    }
    /* __builtin_arm_rsr64("REG"): mrs of the register a string literal names,
       as clang's llvm.read_register */
    if (name == "arm_rsr64" && call_node.arguments_count() == 1 &&
        r.target != vir::Target::X8664linux) {
        SemanticIndex literal =
            a.semantics.nodes(call_node.arguments_first())[0];
        while (node(literal).kind == SemanticNode::Kind::Conversion)
            literal =
                node(literal).as<SemanticNode::Kind::Conversion>().operand();
        std::array<char, 64> text = {};
        bool ok = node(literal).kind == SemanticNode::Kind::StringLiteral &&
                  asm_string(node(literal).at, text.data(), text.size()) &&
                  text[0];
        for (size_t i = 0; ok && text[i]; i++)
            ok = (text[i] >= 'a' && text[i] <= 'z') ||
                 (text[i] >= 'A' && text[i] <= 'Z') ||
                 (text[i] >= '0' && text[i] <= '9') || text[i] == '_';
        if (!ok)
            return refused("a system register that is not a name");
        handled = true;
        uint32_t statement = 0;
        if (!r.unit.system_register_asm(text.data(), &statement))
            return refused("a system register of this target");
        const std::array<uint32_t, 5> words = {
            1, 0, static_cast<uint32_t>(AsmKind::Register) << 16, 1, 0};
        return b->inline_assembly(statement, words.data(), words.size(),
                                  vir::Type::I64);
    }
    /* the pointer a result returned in memory is made at, else null */
    if (name == "vcc_result_address" && !call_node.arguments_count()) {
        handled = true;
        if (result_object.id)
            return result_object;
        return constant(Scalar::Ptr, 0);
    }
    /* __builtin_setjmp and __builtin_longjmp (whose second argument is 1) */
    if (name == "setjmp" && call_node.arguments_count() == 1) {
        handled = true;
        Value buffer = value(a.semantics.nodes(call_node.arguments_first())[0]);
        if (!buffer)
            return {};
        return b->set_jump(buffer);
    }
    if (name == "longjmp" && call_node.arguments_count() == 2) {
        handled = true;
        NodeList items = a.semantics.nodes(call_node.arguments_first());
        Value buffer = value(items[0]);
        if (!buffer || !value(items[1]))
            return {};
        b->long_jump(buffer);
        return constant(Scalar::I32, 0);
    }
    if (name == "clear_padding" && call_node.arguments_count() == 1) {
        handled = true;
        return clear_padding(n);
    }
    if ((name == "object_size" || name == "dynamic_object_size") &&
        call_node.arguments_count() == 2) {
        Scalar to = Scalar::U64;
        uint64_t size = 0;
        if (n.evaluation == Constness::Constant || !scalar_of(n.type, to))
            return {};
        handled = true;
        uint64_t mode_value = 4;
        (void)small_constant(a.semantics.nodes(call_node.arguments_first())[1],
                             mode_value);
        if (r.unit.object_size(n, &size) ||
            object_bound_size(a.semantics.nodes(call_node.arguments_first())[0],
                              static_cast<unsigned>(mode_value), size) ||
            object_remaining(a.semantics.nodes(call_node.arguments_first())[0],
                             (mode_value & 1) != 0, size))
            return constant(to, size);
        /* [ext:clang_builtin_functions] not known (a parameter's pointer):
           the largest size, or 0 for the minimum of types 2 and 3; the
           arguments are not evaluated */
        uint64_t kind_value = 0;
        if (!small_constant(a.semantics.nodes(call_node.arguments_first())[1],
                            kind_value))
            return refused("an object size of an unknown kind");
        if (kind_value & 2)
            return constant(to, 0);
        return constant(to, ~uint64_t{0});
    }
    return {};
}

/* the value of a constant expression of integers, comparisons and sums
   ([expr.const]): glibc's `__USE_FORTIFY_LEVEL > 1`; false: another form */
bool Emitter::small_constant(SemanticIndex index, uint64_t &value) const
{
    const SemanticNode &n = node(index);
    if (n.kind == SemanticNode::Kind::Constant) {
        value = n.as<SemanticNode::Kind::Constant>().constant();
        return true;
    }
    Scalar s = Scalar::I64;
    if (!scalar_of(n.type, s) || ::codegen::gen::scalar_is_float(s) ||
        s == Scalar::Ptr || ::codegen::gen::scalar_size(s) > 8)
        return false;
    /* [conv.integral]: the value in the type's width and signedness */
    auto fit = [&](uint64_t v, Scalar t) {
        unsigned bits = 8 * ::codegen::gen::scalar_size(t);
        if (bits < 64)
            v &= (uint64_t{1} << bits) - 1;
        if (bits < 64 && ::codegen::gen::scalar_is_signed(t) &&
            (v >> (bits - 1) & 1))
            v |= ~uint64_t{0} << bits;
        return v;
    };
    if (n.kind == SemanticNode::Kind::Conversion &&
        n.conversion() == ConversionKind::Integral) {
        uint64_t from = 0;
        if (!small_constant(n.as<SemanticNode::Kind::Conversion>().operand(),
                            from))
            return false;
        value = fit(from, s);
        return true;
    }
    if (n.kind != SemanticNode::Kind::Binary)
        return false;
    uint64_t left = 0, right = 0;
    if (!small_constant(n.as<SemanticNode::Kind::Binary>().left(), left) ||
        !small_constant(n.as<SemanticNode::Kind::Binary>().right(), right))
        return false;
    /* (the operands have the common type [expr.arith.conv]: compare in it) */
    Scalar common = Scalar::I64;
    if (!scalar_of(node(n.as<SemanticNode::Kind::Binary>().left()).type,
                   common) ||
        ::codegen::gen::scalar_is_float(common) || common == Scalar::Ptr)
        return false;
    left = fit(left, common);
    right = fit(right, common);
    bool is_signed = ::codegen::gen::scalar_is_signed(common);
    auto l = static_cast<int64_t>(left), r2 = static_cast<int64_t>(right);
    auto less = [&] {
        if (is_signed)
            return l < r2;
        return left < right;
    };
    switch (preprocessing_op_or_punc_primary(n.operator_token())) {
    case PreprocessingOpOrPunc::Greater:
        value = !less() && left != right;
        return true;
    case PreprocessingOpOrPunc::GreaterEqual:
        value = !less();
        return true;
    case PreprocessingOpOrPunc::Less:
        value = less();
        return true;
    case PreprocessingOpOrPunc::LessEqual:
        value = less() || left == right;
        return true;
    case PreprocessingOpOrPunc::EqualEqual:
        value = left == right;
        return true;
    case PreprocessingOpOrPunc::ExclamationEqual:
        value = left != right;
        return true;
    case PreprocessingOpOrPunc::Plus:
        value = fit(left + right, s);
        return true;
    default:
        return false;
    }
}

/* [ext:clang_builtin_functions] a trailing array member is a flexible
   array member for object sizes as -fstrict-flex-arrays says: level 0 any
   bound, 1 up to one element, 2 none but zero; an incomplete one always */
/* offset += count * step, refused where it would leave a range no object
   has (2^31 of each factor keeps the sum of such in int64_t) */
bool Emitter::scaled_offset(uint64_t count, uint64_t step, int64_t &offset)
{
    constexpr uint64_t limit = uint64_t{1} << 31;
    if (count > limit || step > limit)
        return false;
    auto moved = static_cast<int64_t>(count * step);
    if (offset > (int64_t{1} << 62) || offset < -(int64_t{1} << 62))
        return false;
    offset += moved;
    return true;
}

bool Emitter::flexible_member(EntityIndex member) const
{
    const Entity &m = a.entity_table[member];
    QualifiedType t = m.type;
    if (record(t).kind != Type::Kind::Array)
        return false;
    EntityIndex last;
    for (sema::Field k : a.members_of(a.class_of(m.enclosing)))
        if (!a.entity_table[k].base_subobject)
            last = k;
    if (last != member)
        return false;
    const struct Type &array = record(t);
    if (!array.bound_known)
        return true;
    int level = r.unit.strict_flex_arrays();
    return level == 0 || (level == 1 && array.bound <= 1) ||
           (level == 2 && array.bound == 0);
}

bool Emitter::lvalue_bound(SemanticIndex index, ObjectBound &bound,
                           unsigned mode, unsigned depth) const
{
    if (depth > 64)
        return false;
    const SemanticNode &n = node(index);
    switch (n.kind) {
    case SemanticNode::Kind::Entity: {
        if (n.op || a.entity_table[n.entity_a()].kind != Entity::Kind::Variable)
            return false;
        QualifiedType declared = a.entity_table[n.entity_a()].type;
        QualifiedType to;
        if (referee_of(declared, to))
            return false;
        uint64_t size = a.size_of_type(declared);
        if (size == 0)
            return false;
        bound = {.whole = static_cast<int64_t>(size),
                 .sub = static_cast<int64_t>(size),
                 .offset = 0,
                 .storage = true,
                 .storage_type = declared};
        return true;
    }
    case SemanticNode::Kind::Member: {
        auto member_node = n.as<SemanticNode::Kind::Member>();
        const Entity &m = a.entity_table[n.entity_b()];
        QualifiedType referent;
        /* (a reference member designates its referent, not storage of the
           enclosing object) */
        if (m.bit_field || referee_of(m.type, referent))
            return false;
        bool flexible = flexible_member(n.entity_b());
        uint64_t size = a.size_of_type(m.type);
        if (!lvalue_bound(member_node.object(), bound, mode, depth + 1)) {
            /* the array's declared bound does not depend on the unknown
               enclosing allocation */
            const struct Type &t = record(m.type);
            if (t.kind != Type::Kind::Array || !t.bound_known ||
                (flexible && mode != 3))
                return false;
            bound = {.whole = -1,
                     .sub = static_cast<int64_t>(size),
                     .offset = 0,
                     .storage = true,
                     .storage_type = m.type};
            return true;
        }
        bound.offset += static_cast<int64_t>(m.details().offset);
        bool complete = record(m.type).kind != Type::Kind::Array ||
                        record(m.type).bound_known;
        if (mode == 3 || !flexible || (bound.storage && complete))
            bound.sub = bound.offset + static_cast<int64_t>(size);
        bound.storage = true;
        bound.storage_type = m.type;
        return true;
    }
    case SemanticNode::Kind::Subscript: {
        auto subscript_node = n.as<SemanticNode::Kind::Subscript>();
        /* (the node holds the pointer operand first, however it was written) */
        SemanticIndex base = subscript_node.base();
        SemanticIndex element = subscript_node.index();
        uint64_t value = 0;
        if (!pointer_bound(base, bound, mode, depth + 1) ||
            !small_constant(element, value) ||
            record(node(base).type).kind != Type::Kind::Pointer)
            return false;
        uint64_t step = a.size_of_type(record(node(base).type).operand);
        if (!scaled_offset(value, step, bound.offset))
            return false;
        Type::Kind selected = record(n.type).kind;
        if ((selected == Type::Kind::ClassType ||
             selected == Type::Kind::Array) &&
            bound.storage) {
            QualifiedType held = bound.storage_type;
            if (record(held).kind == Type::Kind::Array)
                held = record(held).operand;
            if (held.unqualified() == n.type.unqualified())
                bound.sub =
                    bound.offset + static_cast<int64_t>(a.size_of_type(n.type));
        }
        if (bound.storage &&
            record(bound.storage_type).kind == Type::Kind::Array)
            bound.storage_type = record(bound.storage_type).operand;
        return true;
    }
    case SemanticNode::Kind::Indirection:
        return pointer_bound(n.as<SemanticNode::Kind::Indirection>().operand(),
                             bound, mode, depth + 1);
    default:
        return false;
    }
}

bool Emitter::pointer_bound(SemanticIndex index, ObjectBound &bound,
                            unsigned mode, unsigned depth) const
{
    if (depth > 64)
        return false;
    const SemanticNode &n = node(index);
    switch (n.kind) {
    case SemanticNode::Kind::Address:
        return lvalue_bound(n.as<SemanticNode::Kind::Address>().operand(),
                            bound, mode, depth + 1);
    case SemanticNode::Kind::Conversion: {
        SemanticIndex operand =
            n.as<SemanticNode::Kind::Conversion>().operand();
        if (n.conversion() == ConversionKind::ArrayToPointer)
            return lvalue_bound(operand, bound, mode, depth + 1);
        if (record(n.type).kind != Type::Kind::Pointer ||
            n.conversion() == ConversionKind::LvalueToRvalue ||
            record(node(operand).type).kind != Type::Kind::Pointer ||
            !pointer_bound(operand, bound, mode, depth + 1))
            return false;
        /* [conv.ptr]/3: a non-virtual base is at its offset in the derived
           object */
        if (n.conversion() == ConversionKind::DerivedToBase ||
            n.conversion() == ConversionKind::BaseToDerived) {
            const Entity &base = a.entity_table[n.entity_b()];
            if (base.virtual_base)
                return false;
            auto moved = static_cast<int64_t>(base.details().offset);
            if (n.conversion() == ConversionKind::BaseToDerived)
                moved = -moved;
            bound.offset += moved;
        }
        /* a pointer cast to another record: the subobject is the object */
        QualifiedType target = record(n.type).operand;
        if (record(target).kind == Type::Kind::ClassType) {
            QualifiedType held = bound.storage_type;
            if (bound.storage && record(held).kind == Type::Kind::Array)
                held = record(held).operand;
            if (!bound.storage || held.unqualified() != target.unqualified()) {
                bound.sub = bound.whole;
                bound.storage = false;
            }
        }
        return true;
    }
    case SemanticNode::Kind::Binary: {
        auto binary_node = n.as<SemanticNode::Kind::Binary>();
        PreprocessingOpOrPunc op = n.operator_token();
        if ((op != PreprocessingOpOrPunc::Plus &&
             op != PreprocessingOpOrPunc::Minus) ||
            record(n.type).kind != Type::Kind::Pointer)
            return false;
        uint64_t value = 0;
        SemanticIndex pointer = binary_node.left();
        SemanticIndex count = binary_node.right();
        /* (n + p is p + n) */
        if (op == PreprocessingOpOrPunc::Plus &&
            record(node(pointer).type).kind != Type::Kind::Pointer)
            std::swap(pointer, count);
        if (!small_constant(count, value) ||
            !pointer_bound(pointer, bound, mode, depth + 1))
            return false;
        uint64_t step = a.size_of_type(record(n.type).operand);
        if (op == PreprocessingOpOrPunc::Minus) {
            int64_t delta = 0;
            if (!scaled_offset(value, step, delta))
                return false;
            bound.offset -= delta;
            return true;
        }
        return scaled_offset(value, step, bound.offset);
    }
    default:
        return false;
    }
}

bool Emitter::object_bound_size(SemanticIndex pointer, unsigned mode,
                                uint64_t &size) const
{
    ObjectBound bound;
    if (mode > 3 || !pointer_bound(pointer, bound, mode, 0))
        return false;
    int64_t end = bound.whole;
    if ((mode & 1) && (bound.whole < 0 || bound.sub < bound.whole))
        end = bound.sub;
    if (end < 0)
        return false;
    size = 0;
    if (bound.offset >= 0 && bound.offset <= end)
        size = static_cast<uint64_t>(end - bound.offset);
    return true;
}

/* __builtin_object_size of a pointer into a variable: the bytes from it to
   the end of the object, through array decay, pointer casts and a constant
   offset ([ext:clang_builtin_functions]); false: not such a form */
/* the variable a member or constant-subscript lvalue lies in and its byte
   offset there ([ext:clang_builtin_functions]); false: another form */
bool Emitter::designated_offset(SemanticIndex index, EntityIndex &root,
                                uint64_t &offset) const
{
    const SemanticNode &n = node(index);
    QualifiedType to;
    switch (n.kind) {
    case SemanticNode::Kind::Entity:
        if (n.op ||
            a.entity_table[n.entity_a()].kind != Entity::Kind::Variable ||
            referee_of(a.entity_table[n.entity_a()].type, to))
            return false;
        root = n.entity_a();
        offset = 0;
        return true;
    case SemanticNode::Kind::Member: {
        auto member = n.as<SemanticNode::Kind::Member>();
        const Entity &field = a.entity_table[member.member()];
        /* (a reference member designates its referent, not storage here) */
        if (field.kind != Entity::Kind::Variable || field.bit_field ||
            referee_of(field.type, to))
            return false;
        if (!designated_offset(member.object(), root, offset))
            return false;
        offset += field.details().offset;
        return true;
    }
    case SemanticNode::Kind::Subscript: {
        auto element = n.as<SemanticNode::Kind::Subscript>();
        /* (the array operand decayed to a pointer) */
        SemanticIndex array = element.base();
        while (node(array).kind == SemanticNode::Kind::Conversion &&
               node(array).conversion() != ConversionKind::LvalueToRvalue)
            array = node(array).as<SemanticNode::Kind::Conversion>().operand();
        if (record(node(array).type).kind != Type::Kind::Array ||
            node(element.index()).kind != SemanticNode::Kind::Constant ||
            !designated_offset(array, root, offset))
            return false;
        offset += node(element.index()).value * a.size_of_type(n.type);
        return true;
    }
    default:
        return false;
    }
}

/* __builtin_object_size of the address of a member or element: the bytes
   from it to the end of the variable (types 0 and 2) or of the subobject
   it is (1 and 3) */
bool Emitter::member_remaining(SemanticIndex lvalue, bool closest,
                               uint64_t &remaining) const
{
    EntityIndex root = {};
    uint64_t offset = 0;
    if (!designated_offset(lvalue, root, offset))
        return false;
    /* (the closest subobject's extent is object_bound_size's: the element's
       size is not the bytes left in its array) */
    if (closest)
        return false;
    uint64_t whole = a.size_of_type(a.entity_table[root].type);
    if (offset > whole)
        return false;
    remaining = whole - offset;
    return true;
}

bool Emitter::object_remaining(SemanticIndex index, bool closest,
                               uint64_t &remaining) const
{
    const SemanticNode &n = node(index);
    QualifiedType to;
    switch (n.kind) {
    case SemanticNode::Kind::Conversion:
        /* (array decay and pointer conversions: the same address) */
        if (record(n.type).kind != Type::Kind::Pointer ||
            n.conversion() == ConversionKind::LvalueToRvalue)
            return false;
        return object_remaining(
            n.as<SemanticNode::Kind::Conversion>().operand(), closest,
            remaining);
    case SemanticNode::Kind::Member:
    case SemanticNode::Kind::Subscript:
        /* (an array member or element, decayed) */
        if (record(n.type).kind != Type::Kind::Array)
            return false;
        return member_remaining(index, closest, remaining);
    case SemanticNode::Kind::Address:
    case SemanticNode::Kind::Entity: {
        SemanticIndex object = index;
        if (n.kind == SemanticNode::Kind::Address)
            object = n.as<SemanticNode::Kind::Address>().operand();
        const SemanticNode &x = node(object);
        if (x.kind == SemanticNode::Kind::Member ||
            x.kind == SemanticNode::Kind::Subscript)
            return member_remaining(object, closest, remaining);
        if (x.kind != SemanticNode::Kind::Entity || x.op ||
            a.entity_table[x.entity_a()].kind != Entity::Kind::Variable)
            return false;
        QualifiedType declared = a.entity_table[x.entity_a()].type;
        if (referee_of(declared, to))
            return false;
        /* (a pointer variable's own bytes are not what it points to) */
        if (n.kind == SemanticNode::Kind::Entity &&
            record(declared).kind != Type::Kind::Array)
            return false;
        remaining = a.size_of_type(declared);
        return remaining != 0;
    }
    case SemanticNode::Kind::Binary: {
        auto binary_node = n.as<SemanticNode::Kind::Binary>();
        if (n.operator_token() != PreprocessingOpOrPunc::Plus ||
            node(binary_node.right()).kind != SemanticNode::Kind::Constant ||
            record(n.type).kind != Type::Kind::Pointer)
            return false;
        uint64_t step = a.size_of_type(record(n.type).operand);
        uint64_t offset = node(binary_node.right()).value * step;
        if (!object_remaining(binary_node.left(), closest, remaining) ||
            offset > remaining)
            return false;
        remaining -= offset;
        return true;
    }
    default:
        return false;
    }
}

/* [ext:gnu_library_builtins] the builtins that need no operation of their
   own; handled: n is one of them (the value none for a void one) */
Value Emitter::builtin(const SemanticNode &n, TokenIndex name,
                       Optional<const Address &> into, bool &handled)
{
    auto call_node = n.as<SemanticNode::Kind::Call>();
    if (!inlined.empty()) {
        /* the stack given back at the return: not built yet.
           (__builtin_constant_p and object_size of a parameter answer as
           in a function called: unknown) */
        OwnedBuffer spelled;
        a.token_spelling(name, spelled.get());
        Name whole = {.text = spelled.data(), .length = spelled.size()};
        if (whole.contains("alloca")) {
            handled = true;
            return refused("alloca in an always_inline function");
        }
    }
    OwnedBuffer spelled;
    a.token_spelling(name, spelled.get());
    auto is = [&](const char *text) {
        size_t length = strlen(text);
        return spelled.size() == length &&
               !memcmp(spelled.data(), text, length);
    };
    NodeList items = a.semantics.nodes(call_node.arguments_first());
    /* (Windows x64's _setjmp is called with the frame: call()) */
    if (r.windows && (is("_setjmp") || is("setjmp"))) {
        handled = false;
        return {};
    }
    Name whole = {.text = spelled.data(), .length = spelled.size()};
    Name rest = whole;
    if (whole.starts_with("__builtin_"))
        rest = whole.from(10);
    if (r.target == vir::Target::X8664linux && rest.starts_with("cpu_")) {
        handled = true;
        return cpu_builtin(n, rest);
    }
    Value of_family = overflow_builtin(n, rest, handled);
    if (handled)
        return of_family;
    /* [ext:clang_builtin_functions] __rbit and __cls are the generic bit reversal and
       count of redundant sign bits, of the operand's width */
    Name bit_name = rest;
    if (rest.starts_with("arm_rbit"))
        bit_name = {.text = "bitreverse", .length = 10};
    else if (rest.starts_with("arm_cls"))
        bit_name = {.text = "clrsb", .length = 5};
    of_family = bit_builtin(n, bit_name, handled);
    if (handled)
        return of_family;
    of_family = atomic_builtin(n, whole, into, handled);
    if (handled)
        return of_family;
    of_family = sync_builtin(n, whole, handled);
    if (handled)
        return of_family;
    of_family = floating_builtin(n, rest, handled);
    if (handled)
        return of_family;
    of_family = wide_count(n, rest, handled);
    if (handled)
        return of_family;
    of_family = target_builtin(n, rest, handled);
    if (handled)
        return of_family;
    handled = true;
    /* [ext:gnu_va_arg] the list is the argument's object, or, of an array
       type (x86-64's), the pointer it decays to */
    const bool starts = is("__builtin_va_start") ||
                        is("__builtin_stdarg_start") ||
                        is("__builtin_c23_va_start");
    if (starts || is("__builtin_va_end")) {
        if (!call_node.arguments_count())
            return {};
        Value list = va_list_address(items[0]);
        if (list && starts)
            b->start_list(list);
        return {};
    }
    if (is("__builtin_va_copy") && call_node.arguments_count() == 2) {
        uint64_t size = 32;
        if (r.windows || r.target == vir::Target::A64Darwin)
            size = 8;
        else if (r.target == vir::Target::X8664linux)
            size = 24;
        Value to = va_list_address(items[0]);
        if (!to)
            return {};
        Value from = va_list_address(items[1]);
        if (from)
            b->copy(to, 8, from, 8, size);
        return {};
    }
    /* [ext:clang_builtin_functions]; the result an int */
    vir::Op bit = vir::Op::Trap;
    bool defined_of_zero = false;
    /* (arm64's clz is defined of zero: the width) */
    defined_of_zero = is("__builtin_arm_clz") || is("__builtin_arm_clz64");
    if (is("__builtin_clz") || is("__builtin_clzl") || is("__builtin_clzll") ||
        defined_of_zero)
        bit = vir::Op::Clz;
    else if (is("__builtin_ctz") || is("__builtin_ctzl") ||
             is("__builtin_ctzll"))
        bit = vir::Op::Ctz;
    else if (is("__builtin_popcount") || is("__builtin_popcountl") ||
             is("__builtin_popcountll"))
        bit = vir::Op::Popcnt;
    else if (is("__builtin_bswap32") || is("__builtin_bswap64"))
        bit = vir::Op::Bswap;
    if (bit != vir::Op::Trap && call_node.arguments_count() == 1) {
        Scalar from = Scalar::I64, to = Scalar::I64;
        if (scalar_of(node(items[0]).type, from) && scalar_of(n.type, to)) {
            Value v = value(items[0]);
            if (!v)
                return {};
            Value made;
            if (bit == vir::Op::Popcnt)
                made = population(v);
            else if (bit == vir::Op::Bswap || defined_of_zero)
                made = b->bits(bit, v);
            else /* (undefined of zero) */
                made = b->bits(bit, v, vir::VirInsnFlagNz);
            if (bit == vir::Op::Bswap)
                return made;
            return b->convert(made, from, to);
        }
    }
    /* a signal fence orders against a handler on the same thread only (a
       compiler barrier); the full fence it is built as is stronger */
    if (is("__c11_atomic_thread_fence") || is("__atomic_thread_fence") ||
        is("__c11_atomic_signal_fence") || is("__atomic_signal_fence")) {
        if (call_node.arguments_count() == 1 && discard(items[0]))
            b->fence();
        return {};
    }
    /* [ext:clang_atomic] the memory order is evaluated; every access is
       sequentially consistent */
    /* [ext:clang_builtin_functions] __sync_swap (p, v) and its sized forms:
       an exchange with no memory order, sequentially consistent */
    if (whole.starts_with("__sync_swap") && call_node.arguments_count() == 2) {
        Scalar held = Scalar::I64;
        if (scalar_of(atomic_held(items[0]), held) &&
            !::codegen::gen::scalar_is_float(held) && held != Scalar::Ptr &&
            held != Scalar::Bool) {
            Value at = value(items[0]);
            if (!at)
                return {};
            Value operand = atomic_operand(items[1], held);
            if (!operand)
                return {};
            uint32_t width = ::codegen::gen::scalar_size(held);
            Place p = {.address = at, .scalar = held, .align = width};
            Value old = b->atomic_exchange(p, operand);
            if (width >= 4)
                return old;
            return b->convert(old, Scalar::I32, held);
        }
    }
    /* [ext:clang_atomic] __atomic_fetch_min and _max give the value before,
       __atomic_min_fetch and _max_fetch the one stored; the memory order is
       evaluated, every access is sequentially consistent (words of 4 and 8
       bytes) */
    {
        const bool after = is("__atomic_min_fetch") || is("__atomic_max_fetch");
        const bool larger = is("__atomic_fetch_max") ||
                            is("__atomic_max_fetch") ||
                            is("__c11_atomic_fetch_max");
        if ((after || larger || is("__atomic_fetch_min") ||
             is("__c11_atomic_fetch_min")) &&
            call_node.arguments_count() == 3) {
            Scalar held = Scalar::I64;
            if (scalar_of(atomic_held(items[0]), held) &&
                !::codegen::gen::scalar_is_float(held) && held != Scalar::Ptr &&
                held != Scalar::Bool) {
                Value at = value(items[0]);
                if (!at)
                    return {};
                Value operand = atomic_operand(items[1], held);
                if (!operand || !discard(items[2]))
                    return {};
                uint32_t width = ::codegen::gen::scalar_size(held);
                Place word = {.address = at,
                              .scalar = atomic_scalar(width),
                              .align = width};
                Value stored;
                Value old =
                    atomic_extremum(word, operand, larger, held, stored);
                if (after)
                    return stored;
                return old;
            }
        }
    }
    /* [ext:gnu_library_builtins] a flag is a byte: test_and_set exchanges 1
       into it and gives whether it was set, clear stores 0; the memory order
       is evaluated, every access is sequentially consistent */
    if ((is("__atomic_test_and_set") || is("__atomic_clear")) &&
        call_node.arguments_count() == 2) {
        const bool set = is("__atomic_test_and_set");
        Value at = value(items[0]);
        if (!at)
            return {};
        if (!discard(items[1]))
            return {};
        Place flag = {.address = at, .scalar = Scalar::U8, .align = 1};
        int64_t stored = 0;
        if (set)
            stored = 1;
        Value byte = b->convert(b->integer(vir::Type::I32, stored), Scalar::I32,
                                Scalar::U8);
        if (!set) {
            b->atomic_store(flag, byte);
            return {};
        }
        Value old =
            b->convert(b->atomic_exchange(flag, byte), Scalar::I32, Scalar::U8);
        Scalar to = Scalar::Bool;
        if (!scalar_of(n.type, to))
            return {};
        Value was_set =
            b->compare(Compare::Ne, old, b->integer(vir::Type::I32, 0), false);
        return b->convert(was_set, Scalar::Bool, to);
    }
    bool load = is("__atomic_load_n") || is("__c11_atomic_load");
    bool store = is("__atomic_store_n") || is("__c11_atomic_store");
    bool swap = is("__atomic_exchange_n") || is("__c11_atomic_exchange");
    bool add = is("__atomic_fetch_add") || is("__c11_atomic_fetch_add") ||
               is("__atomic_add_fetch");
    if (load || store || swap || add) {
        uint32_t values = 2;
        if (load)
            values = 1;
        Scalar s_value = Scalar::I64;
        if (call_node.arguments_count() == values + 1 &&
            scalar_of(atomic_held(items[0]), s_value) &&
            !::codegen::gen::scalar_is_float(s_value) &&
            s_value != Scalar::Ptr) {
            Value at = value(items[0]);
            if (!at)
                return {};
            Value operand;
            if (!load) {
                operand = atomic_operand(items[1], s_value);
                if (!operand)
                    return {};
                if (s_value == Scalar::Bool)
                    operand = b->convert(operand, s_value, Scalar::U8);
            }
            if (!discard(items[values]))
                return {};
            uint32_t size = ::codegen::gen::scalar_size(s_value);
            Scalar held_as = s_value;
            if (s_value == Scalar::Bool)
                held_as = Scalar::U8;
            Place p = {.address = at, .scalar = held_as, .align = size};
            /* (SPEC-vir.md: a narrow atomic gives its bytes zero-extended) */
            auto extended = [&](Value v) {
                if (size >= 4)
                    return v;
                return b->convert(v, Scalar::I32, s_value);
            };
            if (load)
                return extended(b->atomic_load(p));
            if (store) {
                b->atomic_store(p, operand);
                return {};
            }
            if (swap)
                return extended(b->atomic_exchange(p, operand));
            Value old = b->atomic_add(p, operand);
            if (!is("__atomic_add_fetch"))
                return extended(old);
            return extended(b->binary(::codegen::gen::Binary::Add, old, operand,
                                      false, false));
        }
    }
    /* (verbose_trap's operands are string literals) */
    if (is("__builtin_trap") || is("__builtin_unreachable") ||
        is("__builtin_verbose_trap")) {
        b->trap();
        return {};
    }
    /* [ext:gnu_library_builtins] a return address needs no decoding on
       arm64 and x86-64: the pointer itself */
    if (is("__builtin_extract_return_addr") && call_node.arguments_count() == 1)
        return value(items[0]);
    /* FLT_ROUNDS from FPCR.RMode, as clang: (fpcr + (1 << 22)) >> 22 & 3
       (arm64; the C walker refuses it on x86-64 too) */
    if (is("__builtin_flt_rounds") && !call_node.arguments_count() &&
        (r.target == vir::Target::A64Linux ||
         r.target == vir::Target::A64Darwin)) {
        Value fpcr = b->fp_control();
        Value biased =
            b->binary(::codegen::gen::Binary::Add, fpcr,
                      b->integer(vir::Type::I64, 1 << 22), false, false);
        Value mode = b->binary(::codegen::gen::Binary::Shr, biased,
                               b->integer(vir::Type::I64, 22), false, false);
        Value narrow = b->convert(mode, Scalar::I64, Scalar::I32);
        return b->binary(::codegen::gen::Binary::And, narrow,
                         b->integer(vir::Type::I32, 3), false, false);
    }
    /* [ext:clang_builtin_functions] the SSE4.2 crc32 instruction: the accumulator updated
       with the low 1, 2, 4 or 8 bytes of the data (a CRC32C) */
    if (r.target == vir::Target::X8664linux &&
        call_node.arguments_count() == 2 &&
        (is("__builtin_ia32_crc32qi") || is("__builtin_ia32_crc32hi") ||
         is("__builtin_ia32_crc32si") || is("__builtin_ia32_crc32di"))) {
        /* (the instruction needs sse4.2: clang refuses the call without it) */
        if (!r.unit.function_has_x86_feature({.index = r.symbol}, "sse4.2"))
            return refused("a crc32 builtin in a function without the "
                           "sse4.2 target feature");
        uint32_t width_log2 = 0;
        if (is("__builtin_ia32_crc32hi"))
            width_log2 = 1;
        else if (is("__builtin_ia32_crc32si"))
            width_log2 = 2;
        else if (is("__builtin_ia32_crc32di"))
            width_log2 = 3;
        Scalar result = Scalar::U32;
        if (!scalar_of(n.type, result))
            return {};
        Value seed = value(items[0]);
        Value data = value(items[1]);
        if (!seed || !data)
            return {};
        Scalar seed_type = Scalar::U32, data_type = Scalar::U32;
        if (!scalar_of(node(items[0]).type, seed_type) ||
            !scalar_of(node(items[1]).type, data_type))
            return {};
        Value wide_seed = b->convert(seed, seed_type, Scalar::U64);
        Value wide_data = b->convert(data, data_type, Scalar::U64);
        Value updated = b->crc32c(wide_seed, wide_data, width_log2);
        return b->convert(updated, Scalar::U64, result);
    }
    /* [ext:clang_builtin_functions] brk #imm of a 16-bit constant */
    if (is("__builtin_arm_trap") && call_node.arguments_count() == 1 &&
        node(items[0]).evaluation == Constness::Constant &&
        node(items[0]).value <= 0xffff &&
        (r.target == vir::Target::A64Linux ||
         r.target == vir::Target::A64Darwin)) {
        b->debugtrap(static_cast<uint32_t>(node(items[0]).value));
        return {};
    }
    /* (the C walker's immediate: arm64's brk #0xf000, ignored on x86-64) */
    if (is("__builtin_debugtrap") && call_node.arguments_count() == 0) {
        b->debugtrap(0xf000);
        return {};
    }
    /* arm64's hints and barriers: the instruction's word, a barrier's CRm
       (its constant operand) in bits 8-11, as the C walker does */
    struct HintBuiltin {
        const char *name;
        uint32_t word;
        bool barrier;
    };
    static constexpr std::array<HintBuiltin, 10> hint_builtins = {
        {{.name = "__builtin_arm_nop", .word = 0xd503201f, .barrier = false},
         {.name = "__builtin_arm_yield", .word = 0xd503203f, .barrier = false},
         {.name = "__builtin_arm_wfe", .word = 0xd503205f, .barrier = false},
         {.name = "__builtin_arm_wfi", .word = 0xd503207f, .barrier = false},
         {.name = "__builtin_arm_sev", .word = 0xd503209f, .barrier = false},
         {.name = "__builtin_arm_sevl", .word = 0xd50320bf, .barrier = false},
         {.name = "__builtin_arm_clrex", .word = 0xd5033f5f, .barrier = false},
         {.name = "__builtin_arm_isb", .word = 0xd50330df, .barrier = true},
         {.name = "__builtin_arm_dmb", .word = 0xd50330bf, .barrier = true},
         {.name = "__builtin_arm_dsb", .word = 0xd503309f, .barrier = true}}};
    for (const HintBuiltin &h : hint_builtins) {
        if (!is(h.name))
            continue;
        uint32_t word = h.word;
        if (h.barrier) {
            /* (the option is a constant of 4 bits: clang refuses the rest,
               which would otherwise be masked to another barrier) */
            if (call_node.arguments_count() != 1 ||
                node(items[0]).evaluation != Constness::Constant ||
                node(items[0]).value > 15)
                break;
            word |= static_cast<uint32_t>(node(items[0]).value) << 8;
        } else if (call_node.arguments_count() != 0) {
            break;
        }
        b->hint(word);
        return {};
    }
    /* a query of the program text, its operands unevaluated: the value the
       analysis found */
    Scalar s = Scalar::I64;
    /* [ext:gnu_library_builtins] the class of the operand's type, which is not
       evaluated: the analysis folds it where a constant is asked for, not
       in a function body */
    if (is("__builtin_classify_type") && scalar_of(n.type, s)) {
        ConstantValue folded;
        if (a.evaluate_classify_type_builtin(n, folded) == Constness::Constant)
            return constant(s, static_cast<uint64_t>(folded.integer));
    }
    if ((is("__builtin_constant_p") || is("__builtin_is_constant_evaluated") ||
         is("__builtin_classify_type") || is("__atomic_always_lock_free") ||
         is("__builtin_object_size") || is("__builtin_huge_valf") ||
         is("__builtin_inff") || is("__builtin_nanf") ||
         is("__builtin_nansf")) &&
        n.evaluation == Constness::Constant && scalar_of(n.type, s))
        return constant(s, n.value);
    /* (a size the analysis knows and no particular object: lock-free to 8
       bytes, a power of two) */
    if ((is("__atomic_always_lock_free") || is("__atomic_is_lock_free")) &&
        call_node.arguments_count() == 2 &&
        node(items[0]).evaluation == Constness::Constant &&
        node(items[1]).evaluation == Constness::Constant &&
        !node(items[1]).value && node(items[0]).value <= 8 &&
        std::has_single_bit(node(items[0]).value) && scalar_of(n.type, s))
        return constant(s, 1);
    /* [ext:gnu_library_builtins]: an evaluation that is not manifestly
       constant is false */
    if (is("__builtin_is_constant_evaluated") && scalar_of(n.type, s))
        return constant(s, 0);
    /* [ext:clang_builtin_functions] the number of one bits, modulo 2 */
    if ((is("__builtin_parity") || is("__builtin_parityl") ||
         is("__builtin_parityll")) &&
        call_node.arguments_count() == 1) {
        Scalar from = Scalar::I64, to = Scalar::I64;
        if (scalar_of(node(items[0]).type, from) && scalar_of(n.type, to)) {
            Value v = value(items[0]);
            if (!v)
                return {};
            Value ones = b->convert(population(v), from, Scalar::I32);
            Value odd = b->binary(::codegen::gen::Binary::And, ones,
                                  b->integer(vir::Type::I32, 1), false, false);
            return b->convert(odd, Scalar::I32, to);
        }
    }
    /* [ext:clang_builtin_functions] __builtin_isfpclass (x, mask) of a float
       or a double: the bits tested as the classes of the mask (LLVM's
       fpclass: 1 signaling NaN, 2 quiet NaN, 4 -inf, 8 -normal, 16
       -subnormal, 32 -zero, 64 +zero, 128 +subnormal, 256 +normal, 512
       +inf) */
    if (is("__builtin_isfpclass") && call_node.arguments_count() == 2 &&
        node(items[1]).evaluation == Constness::Constant) {
        Scalar from = Scalar::F64, to = Scalar::I32;
        if (scalar_of(node(items[0]).type, from) &&
            (from == Scalar::F32 || from == Scalar::F64) &&
            scalar_of(n.type, to)) {
            const auto mask = static_cast<uint64_t>(node(items[1]).value);
            Value operand = value(items[0]);
            if (!operand)
                return {};
            const bool single = from == Scalar::F32;
            vir::Type int_type = vir::Type::I64;
            uint64_t sign_bit = uint64_t{1} << 63,
                     exponent = 0x7ff0000000000000;
            uint64_t quiet = uint64_t{1} << 51, smallest = uint64_t{1} << 52;
            if (single) {
                int_type = vir::Type::I32;
                sign_bit = uint64_t{1} << 31;
                exponent = 0x7f800000;
                quiet = uint64_t{1} << 22;
                smallest = uint64_t{1} << 23;
            }
            auto constant_word = [&](uint64_t v) {
                return b->integer(int_type, static_cast<int64_t>(v));
            };
            auto test = [&](Compare c, Value left, uint64_t right) {
                return b->convert(
                    b->compare(c, left, constant_word(right), false),
                    Scalar::Bool, Scalar::I32);
            };
            auto both = [&](Value first, Value second) {
                return b->binary(::codegen::gen::Binary::And, first, second,
                                 false, false);
            };
            Value pattern = b->bitcast(operand, int_type);
            Value magnitude =
                b->binary(::codegen::gen::Binary::And, pattern,
                          constant_word(sign_bit - 1), false, false);
            Value negative =
                test(Compare::Ne,
                     b->binary(::codegen::gen::Binary::And, pattern,
                               constant_word(sign_bit), false, false),
                     0);
            Value positive =
                b->binary(::codegen::gen::Binary::Xor, negative,
                          b->integer(vir::Type::I32, 1), false, false);
            Value nan = test(Compare::Gt, magnitude, exponent);
            Value quiet_set =
                test(Compare::Ne,
                     b->binary(::codegen::gen::Binary::And, magnitude,
                               constant_word(quiet), false, false),
                     0);
            Value quiet_clear =
                b->binary(::codegen::gen::Binary::Xor, quiet_set,
                          b->integer(vir::Type::I32, 1), false, false);
            Value infinite = test(Compare::Eq, magnitude, exponent);
            Value zero = test(Compare::Eq, magnitude, 0);
            Value subnormal = both(test(Compare::Lt, magnitude, smallest),
                                   test(Compare::Ne, magnitude, 0));
            Value normal = both(test(Compare::Ge, magnitude, smallest),
                                test(Compare::Lt, magnitude, exponent));
            struct Class {
                uint64_t bit = 0;
                Value tested;
            };
            const std::array<Class, 10> classes = {
                {{.bit = 1, .tested = both(nan, quiet_clear)},
                 {.bit = 2, .tested = both(nan, quiet_set)},
                 {.bit = 4, .tested = both(infinite, negative)},
                 {.bit = 8, .tested = both(normal, negative)},
                 {.bit = 16, .tested = both(subnormal, negative)},
                 {.bit = 32, .tested = both(zero, negative)},
                 {.bit = 64, .tested = both(zero, positive)},
                 {.bit = 128, .tested = both(subnormal, positive)},
                 {.bit = 256, .tested = both(normal, positive)},
                 {.bit = 512, .tested = both(infinite, positive)}}};
            Value made = b->integer(vir::Type::I32, 0);
            for (const Class &c : classes)
                if (mask & c.bit)
                    made = b->binary(::codegen::gen::Binary::Or, made, c.tested,
                                     false, false);
            return b->convert(made, Scalar::I32, to);
        }
    }
    /* [ext:gnu_library_builtins] a NaN is unequal to itself */
    static constexpr std::array<std::pair<const char *, WideClass>, 7>
        wide_classes = {{{"__builtin_iszero", WideClass::Zero},
                         {"__builtin_issubnormal", WideClass::Subnormal},
                         {"__builtin_isnormal", WideClass::Normal},
                         {"__builtin_isnan", WideClass::Nan},
                         {"__builtin_isinf", WideClass::Infinite},
                         {"__builtin_isfinite", WideClass::Finite},
                         {"__builtin_signbit", WideClass::Negative}}};
    for (const auto &[spelling, test_for] : wide_classes)
        if (is(spelling) && call_node.arguments_count() == 1) {
            bool of_wide = false;
            Value v = wide_class_test(n, test_for, of_wide);
            if (of_wide)
                return v;
        }
    if (is("__builtin_isnan") && call_node.arguments_count() == 1) {
        Scalar from = Scalar::F64, to = Scalar::I32;
        if (scalar_of(node(items[0]).type, from) &&
            ::codegen::gen::scalar_is_float(from) && scalar_of(n.type, to)) {
            Value v = value(items[0]);
            if (!v)
                return {};
            return b->convert(b->compare(Compare::Ne, v, v, false),
                              Scalar::Bool, to);
        }
    }
    /* [ext:clang_builtin_functions] the bits rotated, the count taken
       modulo the width */
    bool left = rest.starts_with("rotateleft");
    bool right = rest.starts_with("rotateright");
    if ((left || right) && call_node.arguments_count() == 2) {
        Scalar from = Scalar::U32, by = Scalar::U32;
        if (scalar_of(node(items[0]).type, from) &&
            scalar_of(node(items[1]).type, by)) {
            Value v = value(items[0]);
            if (!v)
                return {};
            Value amount = value(items[1]);
            if (!amount)
                return {};
            amount = b->convert(amount, by, from);
            vir::Type t = ::codegen::gen::scalar_type(from);
            Value mask = b->integer(
                t, int64_t{::codegen::gen::scalar_size(from)} * 8 - 1);
            Value back = b->binary(::codegen::gen::Binary::Sub,
                                   b->integer(t, 0), amount, false, false);
            Value forward = b->binary(::codegen::gen::Binary::And, amount, mask,
                                      false, false);
            back = b->binary(::codegen::gen::Binary::And, back, mask, false,
                             false);
            if (right) {
                Value held = forward;
                forward = back;
                back = held;
            }
            Value first_operand_13761 = op(Binary::Shl, v, forward);
            Value second_operand_13761 = op(Binary::Shr, v, back);
            Value turned =
                op(Binary::Or, first_operand_13761, second_operand_13761);
            if (::codegen::gen::scalar_size(from) < 4)
                return b->convert(turned, Scalar::I32, from);
            return turned;
        }
    }
    /* [expr.prim]: a hint, which this builder has no use for (its operands
       are not evaluated, as clang's of one with side effects) */
    if (is("__builtin_assume"))
        return {};
    /* [ext:clang_builtin_functions] hints: the arguments are evaluated */
    bool signal_fence = is("__c11_atomic_signal_fence");
    if (signal_fence || is("__builtin_assume_separate_storage") ||
        is("__builtin_assume_dereferenceable") || is("__builtin_prefetch")) {
        for (uint32_t i = 0; i < call_node.arguments_count(); i++)
            if (!discard(items[i]))
                return {};
        /* (a signal fence keeps the compiler's order: VIR's only barrier
           is the full one) */
        if (signal_fence)
            b->fence();
        return {};
    }
    /* [ext:gnu_library_builtins] a query the analysis did not decide: its
       operand is not evaluated and the answer is no, as clang's at -O0 */
    if (is("__builtin_constant_p") && n.evaluation != Constness::Constant &&
        scalar_of(n.type, s))
        return constant(s, 0);
    if ((is("__builtin_inff") || is("__builtin_huge_valf")) &&
        !call_node.arguments_count())
        return b->floating(vir::Type::F32, positive_infinity);
    /* (infl and huge_vall where long double is double) */
    if ((is("__builtin_inf") || is("__builtin_huge_val") ||
         ((is("__builtin_infl") || is("__builtin_huge_vall")) &&
          scalar_of(n.type, s))) &&
        !call_node.arguments_count())
        return b->floating(vir::Type::F64, positive_infinity);
    /* [ext:gnu_library_builtins] the classifications, by ordered
       comparisons */
    bool infinite = is("__builtin_isinf"), finite = is("__builtin_isfinite");
    bool zero_test = is("__builtin_iszero");
    if ((infinite || finite || zero_test) && call_node.arguments_count() == 1) {
        Scalar from = Scalar::F64, to = Scalar::I32;
        if (scalar_of(node(items[0]).type, from) &&
            ::codegen::gen::scalar_is_float(from) && scalar_of(n.type, to)) {
            Value v = value(items[0]);
            if (!v)
                return {};
            vir::Type t = ::codegen::gen::scalar_type(from);
            if (zero_test)
                return b->convert(
                    b->compare(Compare::Eq, v, b->floating(t, 0), false),
                    Scalar::I32, to);
            Value high = b->floating(t, positive_infinity);
            Value low = b->floating(t, -positive_infinity);
            Value test;
            if (infinite) {
                Value at_high = b->compare(Compare::Eq, v, high, false);
                Value at_low = b->compare(Compare::Eq, v, low, false);
                test = op(Binary::Or, at_high, at_low);
            } else {
                Value under_high = b->compare(Compare::Lt, v, high, false);
                Value over_low = b->compare(Compare::Gt, v, low, false);
                test = op(Binary::And, under_high, over_low);
            }
            return b->convert(test, Scalar::I32, to);
        }
    }
    if (is("__builtin_assume_aligned") && (call_node.arguments_count() == 2 ||
                                           call_node.arguments_count() == 3)) {
        Value v = value(items[0]);
        for (uint32_t i = 1; v && i < call_node.arguments_count(); i++)
            if (!discard(items[i]))
                return {};
        return v;
    }
    /* [ext:gnu_library_builtins] the stack frame's */
    if ((is("__builtin_alloca") || is("__builtin_alloca_uninitialized")) &&
        call_node.arguments_count() == 1) {
        Scalar from = Scalar::U64;
        if (scalar_of(node(items[0]).type, from)) {
            Value size = value(items[0]);
            if (!size)
                return {};
            return b->stack_allocate(b->convert(size, from, Scalar::I64));
        }
    }
    /* [ext:gnu_library_builtins] FLT_ROUNDS: arm64's FPCR.RMode plus one,
       mod 4; x86-64's MXCSR.RC (nearest, down, up, zero) as 1, 3, 2, 0 */
    if (is("__builtin_flt_rounds") && !call_node.arguments_count() &&
        scalar_of(n.type, s)) {
        using ::codegen::gen::Binary;
        Value mode;
        if (r.target == vir::Target::X8664linux) {
            Value csr;
            if (!x86_instruction(n, Name{.text = "_mm_getcsr", .length = 10},
                                 csr))
                return refused("a rounding mode");
            Value rc = b->binary(Binary::And,
                                 b->binary(Binary::Shr, csr,
                                           b->integer(vir::Type::I32, 13),
                                           false, false),
                                 b->integer(vir::Type::I32, 3), false, false);
            Value table = b->integer(vir::Type::I32, 0x2d);
            mode = b->binary(Binary::And,
                             b->binary(Binary::Shr, table,
                                       b->binary(Binary::Shl, rc,
                                                 b->integer(vir::Type::I32, 1),
                                                 false, false),
                                       false, false),
                             b->integer(vir::Type::I32, 3), false, false);
        } else {
            Value x = b->binary(Binary::Add, b->fp_control(),
                                b->integer(vir::Type::I64, int64_t{1} << 22),
                                false, false);
            x = b->binary(Binary::Shr, x, b->integer(vir::Type::I64, 22), false,
                          false);
            mode =
                b->binary(Binary::And, b->convert(x, Scalar::I64, Scalar::I32),
                          b->integer(vir::Type::I32, 3), false, false);
        }
        return b->convert(mode, Scalar::I32, s);
    }
    /* (a size the analysis knows: lock-free to 8 bytes, a power of two) */
    if (is("__c11_atomic_is_lock_free") && call_node.arguments_count() == 1 &&
        node(items[0]).evaluation == Constness::Constant &&
        node(items[0]).value <= 8 &&
        std::has_single_bit(node(items[0]).value) && scalar_of(n.type, s))
        return constant(s, 1);
    /* the stack pointer, after the prologue (as clang) */
    if (is("__builtin_stack_address") && !call_node.arguments_count())
        return b->stack_save();
    bool frame = is("__builtin_frame_address");
    if ((frame || is("__builtin_return_address")) &&
        call_node.arguments_count() == 1 &&
        node(items[0]).evaluation == Constness::Constant) {
        auto level = static_cast<uint32_t>(node(items[0]).value);
        if (frame)
            return b->frame_address(level);
        return b->return_address(level);
    }
    /* [ext:gnu_library_builtins] the first two exception registers are
       DWARF's 0 and 1 on both targets */
    if (is("__builtin_eh_return_data_regno") &&
        call_node.arguments_count() == 1 &&
        node(items[0]).evaluation == Constness::Constant &&
        node(items[0]).value < 2 && scalar_of(n.type, s))
        return constant(s, node(items[0]).value);
    /* [ext:gnu_library_builtins] normal and subnormal values by ordered
       comparisons with the least normal one */
    bool normal = is("__builtin_isnormal");
    if ((normal || is("__builtin_issubnormal")) &&
        call_node.arguments_count() == 1) {
        Scalar from = Scalar::F64, to = Scalar::I32;
        if (scalar_of(node(items[0]).type, from) &&
            ::codegen::gen::scalar_is_float(from) && scalar_of(n.type, to)) {
            Value v = value(items[0]);
            if (!v)
                return {};
            vir::Type t = ::codegen::gen::scalar_type(from);
            double least = std::numeric_limits<double>::min();
            if (from == Scalar::F32)
                least = std::numeric_limits<float>::min();
            Value low = b->floating(t, least),
                  negative = b->floating(t, -least);
            Value test;
            if (normal) {
                Value high = b->floating(t, positive_infinity);
                Value bottom = b->floating(t, -positive_infinity);
                Value first_operand_13885 =
                    b->compare(Compare::Ge, v, low, false);
                Value second_operand_13885 =
                    b->compare(Compare::Lt, v, high, false);
                Value above =
                    op(Binary::And, first_operand_13885, second_operand_13885);
                Value first_operand_13889 =
                    b->compare(Compare::Le, v, negative, false);
                Value second_operand_13889 =
                    b->compare(Compare::Gt, v, bottom, false);
                Value below =
                    op(Binary::And, first_operand_13889, second_operand_13889);
                test = op(Binary::Or, above, below);
            } else {
                Value zero = b->floating(t, 0);
                Value first_operand_13896 =
                    b->compare(Compare::Lt, v, zero, false);
                Value second_operand_13896 =
                    b->compare(Compare::Gt, v, zero, false);
                Value nonzero =
                    op(Binary::Or, first_operand_13896, second_operand_13896);
                Value first_operand_13900 =
                    b->compare(Compare::Lt, v, low, false);
                Value second_operand_13900 =
                    b->compare(Compare::Gt, v, negative, false);
                Value small =
                    op(Binary::And, first_operand_13900, second_operand_13900);
                test = op(Binary::And, nonzero, small);
            }
            return b->convert(test, Scalar::I32, to);
        }
    }
    /* [ext:gnu_library_builtins] the sign bit */
    if ((is("__builtin_signbit") || is("__builtin_signbitf")) &&
        call_node.arguments_count() == 1) {
        Scalar from = Scalar::F64, to = Scalar::I32;
        if (scalar_of(node(items[0]).type, from) &&
            ::codegen::gen::scalar_is_float(from) && scalar_of(n.type, to)) {
            Value v = value(items[0]);
            if (!v)
                return {};
            vir::Type t = vir::Type::I64;
            if (from == Scalar::F32)
                t = vir::Type::I32;
            Value negative = b->compare(Compare::Lt, b->bitcast(v, t),
                                        b->integer(t, 0), true);
            return b->convert(negative, Scalar::Bool, to);
        }
    }
    /* [ext:gnu_library_builtins] comparisons false of an unordered pair */
    bool less = is("__builtin_isless"), greater = is("__builtin_isgreater");
    bool less_equal = is("__builtin_islessequal");
    bool greater_equal = is("__builtin_isgreaterequal");
    bool apart = is("__builtin_islessgreater");
    if ((less || greater || less_equal || greater_equal || apart) &&
        call_node.arguments_count() == 2) {
        Scalar first = Scalar::F64, second = Scalar::F64, to = Scalar::I32;
        if (scalar_of(node(items[0]).type, first) &&
            scalar_of(node(items[1]).type, second) &&
            ::codegen::gen::scalar_is_float(first) &&
            ::codegen::gen::scalar_is_float(second) && scalar_of(n.type, to)) {
            Value x = value(items[0]);
            if (!x)
                return {};
            Value y = value(items[1]);
            if (!y)
                return {};
            if (first == Scalar::F32 && second == Scalar::F64)
                x = b->convert(x, first, second);
            else if (first == Scalar::F64 && second == Scalar::F32)
                y = b->convert(y, second, first);
            else if (first != second)
                return refused("a comparison of these floating types");
            Compare c = Compare::Lt;
            if (greater)
                c = Compare::Gt;
            else if (less_equal)
                c = Compare::Le;
            else if (greater_equal)
                c = Compare::Ge;
            Value test = b->compare(c, x, y, false);
            if (apart)
                test =
                    op(Binary::Or, test, b->compare(Compare::Gt, x, y, false));
            return b->convert(test, Scalar::Bool, to);
        }
    }
    /* [ext:clang_builtin_functions] the pointer at the object's start
       (neither target signs it) */
    if (is("__builtin_get_vtable_pointer") &&
        call_node.arguments_count() == 1) {
        Value object = value(items[0]);
        if (!object)
            return {};
        return b->load({.address = object, .scalar = Scalar::Ptr, .align = 8});
    }
    if (is("__builtin_isunordered") && call_node.arguments_count() == 2) {
        Scalar first = Scalar::F64, second = Scalar::F64, to = Scalar::I32;
        if (scalar_of(node(items[0]).type, first) &&
            scalar_of(node(items[1]).type, second) &&
            ::codegen::gen::scalar_is_float(first) &&
            ::codegen::gen::scalar_is_float(second) && scalar_of(n.type, to)) {
            Value x = value(items[0]);
            if (!x)
                return {};
            Value y = value(items[1]);
            if (!y)
                return {};
            Value first_operand_13984 = b->compare(Compare::Ne, x, x, false);
            Value second_operand_13984 = b->compare(Compare::Ne, y, y, false);
            Value test =
                op(Binary::Or, first_operand_13984, second_operand_13984);
            return b->convert(test, Scalar::I32, to);
        }
    }
    /* [ext:clang_builtin_functions] the value or pointer moved to a
       multiple of a power of two */
    bool up = is("__builtin_align_up");
    if ((up || is("__builtin_align_down") || is("__builtin_is_aligned")) &&
        call_node.arguments_count() == 2) {
        Scalar from = Scalar::I64, by = Scalar::I64;
        if (scalar_of(node(items[0]).type, from) &&
            scalar_of(node(items[1]).type, by) && from != Scalar::Bool) {
            Value v = value(items[0]);
            if (!v)
                return {};
            Value boundary = value(items[1]);
            if (!boundary)
                return {};
            Value wide = v;
            if (from != Scalar::Ptr)
                wide = b->convert(v, from, Scalar::I64);
            else
                wide = b->difference(v, b->integer(vir::Type::Ptr, 0));
            Value one = b->integer(vir::Type::I64, 1);
            Value mask = b->binary(::codegen::gen::Binary::Sub,
                                   b->convert(boundary, by, Scalar::I64), one,
                                   false, false);
            Value low = b->binary(::codegen::gen::Binary::And, wide, mask,
                                  false, false);
            if (is("__builtin_is_aligned"))
                return b->compare(Compare::Eq, low,
                                  b->integer(vir::Type::I64, 0), false);
            /* the distance to move: -low down, -value & mask up */
            Value zero = b->integer(vir::Type::I64, 0);
            Value move =
                b->binary(::codegen::gen::Binary::Sub, zero, low, false, false);
            if (up)
                move = b->binary(::codegen::gen::Binary::And,
                                 b->binary(::codegen::gen::Binary::Sub, zero,
                                           wide, false, false),
                                 mask, false, false);
            if (from == Scalar::Ptr)
                return b->offset(v, move);
            return b->convert(b->binary(::codegen::gen::Binary::Add, wide, move,
                                        false, false),
                              Scalar::I64, from);
        }
    }
    /* [ext:clang_builtin_functions] the probability is evaluated, then the
       value is the first argument's */
    if (is("__builtin_expect_with_probability") &&
        call_node.arguments_count() == 3) {
        Value v = value(items[0]);
        if (v && (!discard(items[1]) || !discard(items[2])))
            return {};
        return v;
    }
    /* ffs: one more than the index of the lowest set bit, 0 for 0 */
    if ((is("__builtin_ffs") || is("__builtin_ffsl") ||
         is("__builtin_ffsll")) &&
        call_node.arguments_count() == 1) {
        Scalar from = Scalar::I64, to = Scalar::I64;
        if (scalar_of(node(items[0]).type, from) && scalar_of(n.type, to) &&
            !::codegen::gen::scalar_is_float(from) && from != Scalar::Ptr) {
            Value v = value(items[0]);
            if (!v)
                return {};
            /* (counted on the sign-extended i64: the same trailing zeros, and
               count_zeros is defined for zero on every target, where x86-64's
               bsf is not) */
            Value count = b->convert(
                count_zeros(vir::Op::Ctz, b->convert(v, from, Scalar::I64)),
                Scalar::I64, to);
            Value plus_one = b->binary(
                Binary::Add, count,
                b->integer(::codegen::gen::scalar_type(to), 1), false, false);
            Value nonzero = b->convert(
                b->compare(Compare::Ne, v,
                           b->integer(::codegen::gen::scalar_type(from), 0),
                           false),
                Scalar::Bool, to);
            return b->binary(Binary::Mul, plus_one, nonzero, false, false);
        }
    }
    if (is("__builtin_expect") || is("__builtin_launder")) {
        Value v = value(items[0]);
        /* (the expected value is evaluated) */
        if (v && call_node.arguments_count() == 2 && !discard(items[1]))
            return {};
        return v;
    }
    handled = false;
    return {};
}

/* [stmt.return]/2,3 in an inlined body: the value, the destruction of the
   body's locals, and on to the end of the call */
bool Emitter::inline_return(const SemanticNode &n)
{
    auto return_statement_node = n.as<SemanticNode::Kind::ReturnStatement>();
    if (n.op)
        return refuse("a musttail return in an always_inline function");
    Inlined x = inlined.back();
    if (!x.has_result) {
        if (return_statement_node.operand() &&
            !discard(return_statement_node.operand()))
            return false;
        if (!leave(x.cleanups, false))
            return false;
    } else {
        if (!return_statement_node.operand())
            return refuse("a return without a value");
        QualifiedType to;
        Value v;
        QualifiedType returned =
            record(a.entity_table[x.function].type).operand;
        if (x.in_object && x.named &&
            a.index_of(a.returned_variable(return_statement_node.operand())) ==
                x.named) {
            if (named_flag)
                b->store(
                    {.address = named_flag, .scalar = Scalar::U8, .align = 1},
                    b->integer(vir::Type::I32, 0));
            if (!leave(x.cleanups, false))
                return false;
            clear_pad_flag(named_flag);
        } else if (x.in_object) {
            if (!initialize({.at = x.result.address, .align = x.result.align},
                            returned, return_statement_node.operand()) ||
                !leave(x.cleanups, false))
                return false;
        }
        if (x.in_object) {
            b->branch(x.exit);
            return true;
        }
        if (referee_of(record(a.entity_table[x.function].type).operand, to))
            v = reference(return_statement_node.operand());
        else
            v = value(return_statement_node.operand());
        if (!v || !leave(x.cleanups, false))
            return false;
        b->store(x.result, v);
    }
    b->branch(x.exit);
    return true;
}

/* [ext:gnu_attributes] always_inline: the body of an always_inline function in place of
   its call, at every level: a call would emit a definition clang does not
   and change what the body's stack and frame builtins mean */
bool Emitter::inline_call(const SemanticNode &n, EntityIndex e,
                          Optional<const Address &> into, Value &out)
{
    auto call_node = n.as<SemanticNode::Kind::Call>();
    const Entity &f = a.entity_table[e];
    bool recursive = e == r.function;
    for (const Inlined &x : inlined)
        recursive = recursive || x.function == e;
    if (recursive) {
        /* (a gnu_inline body that names itself calls the external one; any
           other that is inside its own copy is called, as clang's inliner
           leaves the cycle) */
        return false;
    }
    auto refused_here = [this](const char *reason) {
        refuse(reason);
        return true;
    };
    /* [ext:gnu_labels_as_values] a label's address names one block: such a
       function is called, as clang -O0 calls it */
    if (a.takes_label_address(e))
        return false;
    const SemanticNode &body = node(f.definition);
    if (body.kind != SemanticNode::Kind::FunctionBody ||
        body.as<SemanticNode::Kind::FunctionBody>().member_initializers() ||
        body.as<SemanticNode::Kind::FunctionBody>().destructions() ||
        body.as<SemanticNode::Kind::FunctionBody>().handlers())
        return refused_here("an always_inline function of this form");
    const Type &type = record(f.type);
    uint32_t declared = type.parameter_count;
    bool with_this =
        body.as<SemanticNode::Kind::FunctionBody>().parameters_count() ==
        declared + 1;
    if (type.variadic ||
        (!with_this &&
         body.as<SemanticNode::Kind::FunctionBody>().parameters_count() !=
             declared) ||
        call_node.arguments_count() != declared ||
        with_this == !call_node.object())
        return refused_here("an always_inline function of this form");
    if (tail_node == n)
        return refused_here("a musttail call of an always_inline function");
    Signature signature;
    Argument result;
    bool returns = false;
    OwnedArray<Argument> parameters;
    if (!signature_of(f.type, with_this, signature, result, returns, parameters,
                      false))
        return refused_here(signature_reason);
    bool class_result = returns && result.aggregate;
    bool inner = false;
    CheckedSpan<const QualifiedType> types =
        a.type_table.parameters(f.type.unqualified());
    /* the arguments and the object, in the order of a call of the function
       ([expr.call]/7,8; [expr.ass]/1) */
    bool outer_extend = extend_arrays;
    extend_arrays = false;
    Value object;
    if (call_node.object() && !call_node.right_first())
        object = value(call_node.object());
    NodeList items = a.semantics.nodes(call_node.arguments_first());
    OwnedArray<Value> values;
    OwnedArray<Value> right;
    bool reversed =
        call_node.right_first() && !call_node.object() && declared == 2;
    struct ByCallee {
        QualifiedType type;
        Value at;
        /* its exception cleanup, until the body owns the object */
        size_t cleanup;
    };
    OwnedArray<ByCallee> by_callee;
    /* a class parameter is initialized where it will live */
    auto pass = [&](uint32_t i, OwnedArray<Value> &passed) {
        if (!parameters[i].aggregate)
            return argument(parameters[i], items[i], passed);
        if (!can_destroy_temporary(types[i]))
            return refuse("an argument temporary with a destructor");
        uint32_t align = align_of(types[i]);
        Value at = b->slot(a.size_of_type(types[i]), align);
        passed.append(at);
        if (!initialize({.at = at, .align = align}, types[i], items[i]))
            return false;
        /* [expr.call]/7: the caller destroys it, at the end of the full
           expression; one the callee destroys (trivial_abi), when the body
           is left */
        if (a.destroyed_by_callee(types[i])) {
            /* (destroyed if a later argument throws) */
            Cleanup c;
            size_t index = SIZE_MAX;
            if (cleanup_of(types[i], at, c)) {
                c.eh_only = true;
                index = cleanups.size();
                cleanups.append(c);
            }
            by_callee.append({.type = types[i], .at = at, .cleanup = index});
        } else
            temporary_made(types[i], at);
        return true;
    };
    if (reversed && !pass(1, right))
        return true;
    for (uint32_t i = 0; i < declared; i++)
        if (!(reversed && i == 1) && !pass(i, values))
            return true;
    for (Value v : right)
        values.append(v);
    if (call_node.object() && call_node.right_first())
        object = value(call_node.object());
    if (*why)
        return true;
    Inlined frame;
    frame.function = e;
    frame.exit = b->label();
    frame.has_result = returns;
    frame.cleanups = cleanups.size();
    frame.tries = tries.size();
    for (const ByCallee &parameter : by_callee) {
        if (parameter.cleanup != SIZE_MAX)
            cleanups[parameter.cleanup].handed_on = true;
        temporary_made(parameter.type, parameter.at);
    }
    if (class_result) {
        Address x;
        if (into)
            x = *into;
        else
            x = temporary_object(type.operand);
        frame.result = {
            .address = x.at, .scalar = Scalar::I8, .align = x.align};
        frame.in_object = true;
        frame.named = a.index_of(a.named_return_variable(
            body.as<SemanticNode::Kind::FunctionBody>().block()));
        /* (one in an inner block with a destructor is destroyed when its
           block is left without a return: not built yet) */
        QualifiedType destructible;
        inner = frame.named &&
                !declares(body.as<SemanticNode::Kind::FunctionBody>().block(),
                          frame.named) &&
                a.element_destructor(type.operand, destructible);
    } else if (returns) {
        uint32_t size = ::codegen::gen::scalar_size(result.scalar);
        frame.result = {.address = b->slot(size, size),
                        .scalar = result.scalar,
                        .align = size};
    }
    size_t local_mark = locals.size();
    CheckedSpan<const uint32_t> entities = a.semantics.items(
        body.as<SemanticNode::Kind::FunctionBody>().parameters_first());
    for (uint32_t i = 0;
         i < body.as<SemanticNode::Kind::FunctionBody>().parameters_count();
         i++) {
        EntityIndex p = entity_index_in(entities[i]);
        Local l;
        uint32_t k = i;
        if (with_this)
            k = i - 1;
        if ((i || !with_this) && parameters[k].aggregate) {
            l.entity = p;
            l.object = true;
            l.referee = types[k];
            l.place = {.address = values[k],
                       .scalar = Scalar::I8,
                       .align = align_of(types[k])};
            locals.append(l);
            continue;
        }
        QualifiedType held = a.entity_table[p].type;
        /* (an unnamed parameter has no entity: its type is the
           function's) */
        if (!p && !with_this)
            held = parameters[i].type;
        else if (!p && i)
            held = parameters[i - 1].type;
        if (!add_local(p, held, l))
            return true;
        Value v = object;
        if (!with_this)
            v = b->from_piece(values[i], parameters[i].scalar);
        else if (i)
            v = b->from_piece(values[i - 1], parameters[i - 1].scalar);
        b->store(l.place, v);
    }
    bool outer_full = full_expression, outer_members = initializing_members;
    uint32_t outer_branches = branches;
    full_expression = false;
    initializing_members = false;
    branches = 0;
    inlined.append(frame);
    /* (the body's named return object is its own to its gotos) */
    bool outer_destroyed = named_destroyed;
    bool outer_inner = named_inner;
    Value outer_flag = named_flag;
    named_inner = inner;
    named_flag = {};
    Address outer_object = named_object;
    EntityIndex outer_destructor = named_destructor;
    named_destroyed = false;
    size_t outer_labels = label_scope, outer_gotos = goto_scope;
    label_scope = named_labels.size();
    goto_scope = forward_gotos.size();
    uint32_t call_location = location;
    bool outer_nodebug = nodebug_inline;
    nodebug_inline =
        nodebug_inline || a.entity_table[e].gnu_flags.has(GnuFlag::Nodebug);
    bool ok = statement(body.as<SemanticNode::Kind::FunctionBody>().block());
    if (ok && !b->is_terminated()) {
        /* [stmt.return]/2: flowing off the end of a value-returning
           function is undefined */
        if (returns)
            b->trap();
        else if (leave(frame.cleanups, false))
            b->branch(frame.exit);
    }
    inlined.resize(inlined.size() - 1);
    named_destroyed = outer_destroyed;
    named_inner = outer_inner;
    named_flag = outer_flag;
    named_object = outer_object;
    named_destructor = outer_destructor;
    named_labels.resize(label_scope);
    forward_gotos.resize(goto_scope);
    label_scope = outer_labels;
    goto_scope = outer_gotos;
    full_expression = outer_full;
    initializing_members = outer_members;
    branches = outer_branches;
    extend_arrays = outer_extend;
    locals.resize(local_mark);
    if (!ok || *why)
        return true;
    b->place(frame.exit);
    /* (the rest of the calling statement is at its line again) */
    nodebug_inline = outer_nodebug;
    location = call_location;
    if (location)
        b->location(location);
    cleanups.resize(frame.cleanups);
    if (class_result)
        out = frame.result.address;
    else if (returns)
        out = b->load(frame.result);
    return true;
}

/* a builtin that is a call of the C library's function of that name: the
   name, else "" */
static const char *library_builtin(const Name &whole)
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
static common::F128U ceiling(common::F128U q)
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

Value Emitter::call(const SemanticNode &n, Optional<const Address &> into)
{
    auto call_node = n.as<SemanticNode::Kind::Call>();
    /* [class.copy.assign]/9: a trivial assignment operator copies the
       object's bytes, no function is called; written as an operator, the
       right operand first ([expr.ass]/1) */
    if (call_node.object() && !call_node.virtual_call() &&
        call_node.arguments_count() == 1 &&
        node(call_node.callee()).kind == SemanticNode::Kind::Entity &&
        a.entity_table[node(call_node.callee()).entity_a()].trivial) {
        SemanticIndex item = a.semantics.nodes(call_node.arguments_first())[0];
        Value from;
        if (call_node.right_first())
            from = reference(item);
        Value to = value(call_node.object());
        if (to && !call_node.right_first())
            from = reference(item);
        if (!to || !from)
            return {};
        uint32_t align = align_of(n.type);
        copy_object({.at = to, .align = align}, {.at = from, .align = align},
                    n.type);
        return to;
    }
    if (node(call_node.callee()).kind ==
        SemanticNode::Kind::MemberPointerAccess)
        return member_function_call(n, into);
    if (call_node.virtual_call())
        return virtual_call(n, into);
    /* the function named, or its address ([conv.func]) */
    SemanticIndex named = call_node.callee();
    /* [expr.ref]/1: a static member named through an object, which is
       evaluated before the arguments ([expr.call]/8) */
    if (node(named).kind == SemanticNode::Kind::Comma) {
        if (!discard(node(named).as<SemanticNode::Kind::Comma>().left()))
            return {};
        named = node(named).as<SemanticNode::Kind::Comma>().right();
    }
    SemanticIndex function = named;
    if (node(named).kind == SemanticNode::Kind::Conversion &&
        static_cast<ConversionKind>(node(named).op) ==
            ConversionKind::FunctionToPointer)
        named = node(named).as<SemanticNode::Kind::Conversion>().operand();
    if (node(named).kind != SemanticNode::Kind::Entity ||
        a.entity_table[node(named).entity_a()].kind != Entity::Kind::Function) {
        if (call_node.object())
            return refused("a member call through a pointer");
        /* [expr.call]/1: a prvalue of function pointer type, evaluated
           before the arguments ([expr.call]/8) */
        QualifiedType pointer = node(function).type;
        /* [expr.call]/1: a function lvalue, its address */
        if (record(pointer).kind == Type::Kind::Function) {
            Address target;
            if (!address_of(function, target))
                return {};
            NodeList passed = a.semantics.nodes(call_node.arguments_first());
            pending_tail = tail_node == n;
            return call_symbol(target.at, pointer, record(pointer).non_throwing,
                               {}, passed, into);
        }
        if (record(pointer).kind != Type::Kind::Pointer)
            return refused("a call of what is not a function pointer");
        QualifiedType function_type = record(pointer).operand;
        if (record(function_type).kind != Type::Kind::Function)
            return refused("a call of what is not a function pointer");
        Value callee = value(function);
        if (!callee)
            return {};
        NodeList items = a.semantics.nodes(call_node.arguments_first());
        pending_tail = tail_node == n;
        return call_symbol(callee, function_type,
                           record(function_type).non_throwing, {}, items, into);
    }
    EntityIndex e = node(named).entity_a();
    const Entity &f = a.entity_table[e];
    if (f.kind != Entity::Kind::Function || f.immediate) {
        /* [expr.const]/13: an immediate invocation is its value */
        Scalar s = Scalar::I64;
        if (f.immediate && n.evaluation == Constness::Constant &&
            scalar_of(n.type, s) && s != Scalar::Ptr)
            return constant(s, n.value);
        /* (of a void function: nothing, and no refusal) */
        if (f.immediate && record(n.type).kind == Type::Kind::Fundamental &&
            record(n.type).fundamental == FundamentalType::Void)
            return {};
        return refused("a call of an immediate function");
    }
    if (f.gnu_flags & GnuFlag::CoroutineBuiltin) {
        OwnedBuffer spelled;
        a.token_spelling(node(named).at, spelled.get());
        Name whole = {.text = spelled.data(), .length = spelled.size()};
        if (whole.starts_with("__builtin_"))
            return coroutine_builtin(n, whole.from(10));
    }
    /* [ext:gnu_library_builtins] std::move, forward, addressof and their
       kin: the argument's object, no call */
    if (a.cxx_library_builtin(a.function_or_variable_of(e))) {
        if (call_node.arguments_count() != 1)
            return refused("a library builtin of several arguments");
        return reference(a.semantics.nodes(call_node.arguments_first())[0]);
    }
    if (r.windows) {
        /* UCRT's _setjmp takes the frame as a second argument (what its
           unwinding longjmp walks to) */
        OwnedBuffer called_name;
        a.token_spelling(node(named).at, called_name.get());
        Name called = {.text = called_name.data(),
                       .length = called_name.size()};
        if (called == "_setjmp" || called == "setjmp") {
            SymbolIndex setjmp_symbol = r.unit.symbol_of(e);
            if (call_node.arguments_count() != 1 || !setjmp_symbol)
                return refused("a setjmp of another form");
            NodeList passed = a.semantics.nodes(call_node.arguments_first());
            Value buffer = value(passed[0]);
            if (!buffer)
                return {};
            Signature two;
            two.microsoft();
            two.result(Scalar::I32);
            two.parameter(Scalar::Ptr);
            two.parameter(Scalar::Ptr);
            const std::array<Value, 2> arguments = {buffer,
                                                    b->frame_address(0)};
            return b->call(b->symbol_address(setjmp_symbol.index), two,
                           arguments.data(), 2, Scalar::I32, true);
        }
    }
    /* [meta.const.eval]/1: evaluated at run time, false */
    Scalar answered = Scalar::I64;
    if ((f.gnu_flags & GnuFlag::IsConstantEvaluated) &&
        scalar_of(n.type, answered))
        return constant(answered, 0);
    if (f.gnu_flags & GnuFlag::CompilerBuiltin) {
        bool handled = false;
        Value v = builtin(n, node(named).at, into, handled);
        if (handled)
            return v;
    }
    /* (a long double __builtin_ of a library function, which clang folds
       with constant arguments: the library may not be linked) */
    if (wide(n.type)) {
        OwnedBuffer spelled;
        a.token_spelling(node(named).at, spelled.get());
        Name whole = {.text = spelled.data(), .length = spelled.size()};
        Wide w = wide_kind(n.type);
        bool signaling = whole == "__builtin_nansl";
        if ((signaling || whole == "__builtin_nanl") &&
            call_node.arguments_count() == 1 &&
            (w == Wide::Quad || w == Wide::X87)) {
            int fraction = 112;
            if (w == Wide::X87)
                fraction = VSOFTFLOAT_X87_80;
            common::F128U q = 0;
            if (nan_literal(a.semantics.nodes(call_node.arguments_first())[0],
                            fraction, signaling, q)) {
                Address out;
                if (into)
                    out = *into;
                else
                    out = temporary_object(n.type);
                store_quad(out, w, q);
                return out.at;
            }
        }
        if ((whole == "__builtin_huge_vall" || whole == "__builtin_infl") &&
            !call_node.arguments_count() &&
            (w == Wide::Quad || w == Wide::X87)) {
            Address out;
            if (into)
                out = *into;
            else
                out = temporary_object(n.type);
            store_quad(out, w, static_cast<common::F128U>(0x7fff) << 112);
            return out.at;
        }
        /* the sign bit cleared: no library call */
        if (whole == "__builtin_fabsl" && call_node.arguments_count() == 1 &&
            (w == Wide::Quad || w == Wide::X87)) {
            Address from;
            if (!wide_operand(a.semantics.nodes(call_node.arguments_first())[0],
                              from))
                return {};
            Address out;
            if (into)
                out = *into;
            else
                out = temporary_object(n.type);
            uint64_t sign = uint64_t{1} << 63;
            if (w == Wide::X87)
                sign = 0x8000;
            Value low = word_at(from, 0), high = word_at(from, 1);
            store_words(out, low, op(Binary::And, high, word(~sign)));
            return out.at;
        }
        SemanticIndex literal = {};
        if (whole == "__builtin_ceill" && call_node.arguments_count() == 1)
            literal = a.semantics.nodes(call_node.arguments_first())[0];
        if (literal && node(literal).kind == SemanticNode::Kind::Constant &&
            (w == Wide::Quad || w == Wide::X87)) {
            OwnedBuffer digits;
            a.token_spelling(node(literal).at, digits.get());
            size_t length = digits.size();
            if (length && (digits.data()[length - 1] == 'l' ||
                           digits.data()[length - 1] == 'L')) {
                int precision = 112;
                if (w == Wide::X87)
                    precision = VSOFTFLOAT_X87_80;
                common::F128U q =
                    ceiling(common::softfloat_parse_with_precision(
                        digits.data(), length - 1, precision));
                Address out;
                if (into)
                    out = *into;
                else
                    out = temporary_object(n.type);
                store_quad(out, w, q);
                return out.at;
            }
        }
        if (whole.starts_with("__builtin_") && !*library_builtin(whole) &&
            whole != "__builtin_powil")
            return refused("a call of a builtin or attributed function");
    }
    /* [ext:gnu_library_builtins] memcpy of a constant size is the copy: no
       call, so no address of a local leaves */
    bool library =
        f.gnu_flags.has(GnuFlag::LibraryFunction) ||
        (r.builtin_functions && f.c_language_linkage && !f.definition);
    if (library && call_node.arguments_count() == 3 && !into) {
        OwnedBuffer spelled;
        a.token_spelling(node(named).at, spelled.get());
        Name whole = {.text = spelled.data(), .length = spelled.size()};
        NodeList items = a.semantics.nodes(call_node.arguments_first());
        const SemanticNode &size = node(items[2]);
        /* (-fno-builtin-memcpy: the plain name is an ordinary call) */
        if (((whole == "memcpy" && r.builtin_memcpy) ||
             whole == "__builtin_memcpy") &&
            size.evaluation == Constness::Constant && size.value &&
            size.value <= 64) {
            Value to = value(items[0]);
            if (!to)
                return {};
            Value from = value(items[1]);
            if (!from)
                return {};
            b->copy(to, 1, from, 1, size.value);
            return to;
        }
    }
    bool always = f.gnu_flags.has(GnuFlag::AlwaysInline) &&
                  !f.gnu_flags.has(GnuFlag::CompilerBuiltin);
    /* (one with a dynamic exception specification is called: its filter is
       a frame's own) */
    bool filtering = always && r.exceptions && has_filter(f);
    /* what changes nothing about how a call is made */
    GnuFlags harmless = {
        GnuFlag::Noinline, GnuFlag::Noreturn, GnuFlag::Nothrow,
        GnuFlag::LibraryFunction, GnuFlag::Overloadable, GnuFlag::EnableIf,
        GnuFlag::DefaultVisibility, GnuFlag::HiddenVisibility, GnuFlag::Used,
        GnuFlag::Weak, GnuFlag::WeakImport, GnuFlag::Section, GnuFlag::Aligned,
        GnuFlag::AbiTag, GnuFlag::ExcludeFromExplicitInstantiation,
        GnuFlag::Nonnull, GnuFlag::NonnullAll, GnuFlag::DiagnoseIf,
        GnuFlag::Nodebug, GnuFlag::NoInstrument, GnuFlag::NoStackProtector,
        /* (pass_object_size: the size is no argument of the call here) */
        GnuFlag::PassObjectSize,
        /* (the callee keeps more registers than the
                            caller counts on) */
        GnuFlag::PreserveMost, GnuFlag::PreserveAll,
        /* (ignored: no target here is Windows) */
        GnuFlag::Dllimport,
        /* (not inlined: the external definition's) */
        GnuFlag::InlineDefinition};
    /* (always_inline: inlined here, or defined elsewhere and called) */
    GnuFlags inlinable = {GnuFlag::AlwaysInline};
    auto changing = f.gnu_flags.raw() & ~harmless.raw();
    if (always)
        changing &= ~inlinable.raw();
    /* a builtin that is a call of the C library's function of that name */
    uint32_t library_symbol = 0;
    if (changing == GnuFlags{GnuFlag::CompilerBuiltin}.raw()) {
        OwnedBuffer spelled;
        a.token_spelling(node(named).at, spelled.get());
        Name whole = {.text = spelled.data(), .length = spelled.size()};
        const char *library_name = library_builtin(whole);
        /* a long double that is a double (Windows x64): the C library has no ceill, only ceil, as clang's */
        size_t length = strlen(library_name);
        if (r.windows && length > 1 && library_name[length - 1] == 'l') {
            std::array<char, 64> shorter = {};
            snprintf(shorter.data(), shorter.size(), "__builtin_%.*s",
                     static_cast<int>(length - 1), library_name);
            const char *plain = library_builtin(
                {.text = shorter.data(), .length = strlen(shorter.data())});
            if (*plain)
                library_name = plain;
        }
        if (*library_name)
            library_symbol = r.unit.cpu_symbol(library_name, 0).index;
        if (library_symbol)
            changing = 0;
    }
    if (changing) {
        Stencil stencil;
        if (r.target == vir::Target::X8664linux &&
            f.gnu_flags.has(GnuFlag::CompilerBuiltin)) {
            OwnedBuffer spelled;
            a.token_spelling(node(named).at, spelled.get());
            Name whole = {.text = spelled.data(), .length = spelled.size()};
            Value made;
            if (x86_instruction(n, whole, made) ||
                x86_string_compare(n, whole, into, made) ||
                x86_lanes(n, whole, into, made))
                return made;
            if (whole == "__builtin_ia32_pblendvb128" &&
                call_node.arguments_count() == 3) {
                if (blend_bytes(n, into, made))
                    return made;
                return {};
            }
            if (*why)
                return {};
            if (r.unit.stencil(n, e, &stencil)) {
                if (stencil.op.kind != ::codegen::X86Operator::Kind::None)
                    return operator_call(n, stencil.op, into);
                return stencil_call(n, stencil, into);
            }
        }
        return refused("a call of a builtin or attributed function");
    }
    if (always && !filtering && f.definition) {
        Value inlined_value;
        if (inline_call(n, e, into, inlined_value))
            return inlined_value;
    }
    if (r.target == vir::Target::X8664linux &&
        instruction_call(e, call_node.arguments_count())) {
        OwnedBuffer spelled;
        a.token_spelling(node(named).at, spelled.get());
        Value made;
        if (x86_instruction(
                n, {.text = spelled.data(), .length = spelled.size()}, made))
            return made;
        return refused("a call of an instruction's header function");
    }
    SymbolIndex symbol = {.index = library_symbol};
    /* __builtin_powil is a call of a run-time helper, not of powil: x87's
       where long double is, binary128's, or double's where it is no wider */
    if (!symbol) {
        OwnedBuffer spelled;
        a.token_spelling(node(named).at, spelled.get());
        Name whole = {.text = spelled.data(), .length = spelled.size()};
        if (whole == "__builtin_powil") {
            const char *helper = "__powitf2";
            if (r.target == vir::Target::X8664linux)
                helper = "__powixf2";
            else if (a.size_of_type(n.type) == 8)
                helper = "__powidf2";
            symbol = r.unit.cpu_symbol(helper, 0);
        }
    }
    if (!symbol)
        symbol = r.unit.symbol_of(e);
    if (!symbol)
        return refused("a callee without a symbol");
    /* [expr.call]/7: the object argument and the arguments are
       indeterminately sequenced; clang evaluates the object first */
    Value object;
    if (call_node.object() && call_node.right_first())
        late_object = call_node.object();
    else if (call_node.object()) {
        object = value(call_node.object());
        if (!object)
            return {};
    }
    NodeList items = a.semantics.nodes(call_node.arguments_first());
    pending_tail = tail_node == n;
    /* a non-member (or explicit object) assignment operator written as an
       operator */
    right_first = call_node.right_first() && !call_node.object();
    psabi_calls(symbol, node(named).at, f.type, items);
    return call_symbol(b->symbol_address(symbol.index), f.type,
                       function_cannot_throw(f), object, items, into);
}

Value Emitter::atomic_bits(Value v, Scalar s)
{
    if (s == Scalar::Ptr)
        return b->difference(v, b->integer(vir::Type::Ptr, 0));
    if (s == Scalar::F32)
        return b->bitcast(v, vir::Type::I32);
    if (s == Scalar::F64)
        return b->bitcast(v, vir::Type::I64);
    return v;
}

Value Emitter::atomic_value(Value v, Scalar s)
{
    if (s == Scalar::Ptr)
        return b->offset(b->integer(vir::Type::Ptr, 0), v);
    if (::codegen::gen::scalar_is_float(s))
        return b->bitcast(v, ::codegen::gen::scalar_type(s));
    /* a narrow one's high bits are its type's, not the load's */
    if (::codegen::gen::scalar_size(s) < 4)
        return b->convert(v, Scalar::I32, s);
    return v;
}

Place atomic_place(Value at, Scalar s)
{
    uint32_t size = ::codegen::gen::scalar_size(s);
    Scalar raw = s;
    if (s == Scalar::F32)
        raw = Scalar::I32;
    else if (s == Scalar::F64 || s == Scalar::Ptr)
        raw = Scalar::I64;
    return {.address = at, .scalar = raw, .align = size};
}

Value Emitter::atomic_increment(const SemanticNode &n, Place &p)
{
    auto increment_node = n.as<SemanticNode::Kind::Increment>();
    QualifiedType held = record(node(increment_node.operand()).type).operand;
    Scalar s = Scalar::I64;
    if (!atomic_of(node(increment_node.operand()).type, s) ||
        s == Scalar::Bool || ::codegen::gen::scalar_is_float(s))
        return refused("an increment of this atomic");
    uint64_t step = 1;
    if (s == Scalar::Ptr)
        step = a.size_of_type(record(held).operand);
    if (!step)
        return refused("an increment of this atomic");
    Address x;
    if (!address_of(increment_node.operand(), x))
        return {};
    auto k = n.increment();
    auto by = static_cast<int64_t>(step);
    if (k == IncrementKind::PreDecrement || k == IncrementKind::PostDecrement)
        by = -by;
    Place raw = atomic_place(x.at, s);
    Value delta = b->integer(::codegen::gen::scalar_type(raw.scalar), by);
    Value old = b->atomic_add(raw, delta);
    p = {.address = x.at, .scalar = Scalar::I8, .align = x.align};
    if (k == IncrementKind::PostIncrement || k == IncrementKind::PostDecrement)
        return atomic_value(old, s);
    return atomic_value(b->binary(Binary::Add, old, delta, false, false), s);
}

/* E1 = E2 is an atomic store; E1 += E2 and -= of integers of one width an
   atomic read-modify-write ([ext:clang_atomic]); the right operand first */
bool Emitter::atomic_assignment(const SemanticNode &n, Place &p)
{
    auto assignment_node = n.as<SemanticNode::Kind::Assignment>();
    Scalar s = Scalar::I64, right = Scalar::I64;
    auto assigned = preprocessing_op_or_punc_primary(n.operator_token());
    bool plain = assigned == PreprocessingOpOrPunc::Equal;
    /* (a narrow one is only stored: its read-modify-write is not built) */
    const Type &held = record(node(assignment_node.left()).type);
    bool narrow = plain && held.kind == Type::Kind::Atomic &&
                  scalar_of(held.operand, s) && s != Scalar::Bool;
    if ((!narrow && !atomic_of(node(assignment_node.left()).type, s)) ||
        !scalar_of(node(assignment_node.right()).type, right))
        return refuse("an assignment to this atomic");
    PreprocessingOpOrPunc base = assigned;
    Scalar computed = Scalar::I64;
    bool add = false;
    if (!plain) {
        if (!compound_operator(assigned, base) || s == Scalar::Ptr ||
            s == Scalar::Bool ||
            !scalar_of(assignment_node.computation(), computed))
            return refuse("a compound assignment to this atomic");
        /* one read-modify-write instruction; anything else a
           compare-exchange loop */
        add = (base == PreprocessingOpOrPunc::Plus ||
               base == PreprocessingOpOrPunc::Minus) &&
              !::codegen::gen::scalar_is_float(s) &&
              !::codegen::gen::scalar_is_float(computed) &&
              !::codegen::gen::scalar_is_float(right);
    }
    Value v = value(assignment_node.right());
    if (!v)
        return false;
    if (add)
        v = b->convert(v, right, s);
    else if (!plain)
        v = b->convert(v, right, computed);
    Address x;
    if (!address_of(assignment_node.left(), x))
        return false;
    p = {.address = x.at, .scalar = Scalar::I8, .align = x.align};
    Place raw = atomic_place(x.at, s);
    if (plain) {
        b->atomic_store(raw, atomic_bits(v, s));
        return true;
    }
    if (!add)
        return atomic_update(raw, s, computed, base, v);
    if (base == PreprocessingOpOrPunc::Minus)
        v = b->negate(v);
    b->atomic_add(raw, v);
    return true;
}

/* [ext:clang_atomic] raw, holding an s, replaced by (computed)it op v until
   no other write comes between */
bool Emitter::atomic_update(const Place &raw, Scalar s, Scalar computed,
                            PreprocessingOpOrPunc op, Value v)
{
    Label again = b->label(), done = b->label();
    /* (the exchange returns a narrow one zero-extended: so is old) */
    Scalar bits = raw.scalar;
    if (bits == Scalar::I8)
        bits = Scalar::U8;
    else if (bits == Scalar::I16)
        bits = Scalar::U16;
    Place seen = {.address = b->slot(8, 8), .scalar = bits, .align = 8};
    b->store(seen, b->atomic_load(raw));
    b->branch(again);
    b->place(again);
    Value old = b->load(seen);
    Value made = arithmetic(op, b->convert(atomic_value(old, s), s, computed),
                            v, computed);
    if (!made)
        return false;
    Value desired = atomic_bits(b->convert(made, computed, s), s);
    Value found = b->atomic_compare_exchange(raw, old, desired);
    b->store(seen, found);
    b->branch_if(b->compare(Compare::Eq, found, old, false), done, again);
    b->place(done);
    return true;
}

/* a _Complex long double: two wide objects, each part initialized as one;
   the values the C lowering builds from a pair, and the conjugate */
bool Emitter::complex_wide_initialize(const Address &x, QualifiedType t,
                                      SemanticIndex init, bool &handled)
{
    const SemanticNode &n = node(init);
    QualifiedType element = record(t).operand;
    Wide w = wide_kind(element);
    uint64_t size = a.size_of_type(element);
    Address imaginary = {.at = b->offset(x.at, static_cast<int64_t>(size)),
                         .align = align_at(x.align, size)};
    handled = true;
    switch (n.kind) {
    case SemanticNode::Kind::ComplexValue: {
        auto complex_value_node = n.as<SemanticNode::Kind::ComplexValue>();
        return initialize(x, element, complex_value_node.real()) &&
               initialize(imaginary, element, complex_value_node.imaginary());
    }
    case SemanticNode::Kind::ComplexPart: {
        auto complex_part_node = n.as<SemanticNode::Kind::ComplexPart>();
        /* the conjugate: the imaginary part's sign flipped */
        if (n.op != 2)
            return refuse("a complex value");
        Address from;
        if (!object_bytes(complex_part_node.operand(), from))
            return false;
        Address from_imaginary = {
            .at = b->offset(from.at, static_cast<int64_t>(size)),
            .align = align_at(from.align, size)};
        copy_object(x, from, element);
        copy_object(imaginary, from_imaginary, element);
        uint64_t sign = uint64_t{1} << 63;
        if (w == Wide::X87)
            sign = 0x8000;
        store_words(imaginary, word_at(imaginary, 0),
                    op(Binary::Xor, word_at(imaginary, 1), word(sign)));
        return true;
    }
    case SemanticNode::Kind::Zero:
    case SemanticNode::Kind::Call:
    case SemanticNode::Kind::Comma:
    case SemanticNode::Kind::Conditional:
    case SemanticNode::Kind::DefaultArgument:
    case SemanticNode::Kind::DefaultMemberInitializer:
    case SemanticNode::Kind::VaArg:
        handled = false;
        return false;
    case SemanticNode::Kind::Conversion:
        if (n.conversion() == ConversionKind::LvalueToRvalue &&
            !node(n.as<SemanticNode::Kind::Conversion>().operand())
                 .type.cv()
                 .has(cv_volatile)) {
            handled = false;
            return false;
        }
        return refuse("a conversion to a complex long double");
    default:
        return refuse("a complex long double value");
    }
}

bool Emitter::complex_initialize(const Address &x, QualifiedType t,
                                 SemanticIndex init, bool &handled)
{
    const SemanticNode &n = node(init);
    QualifiedType element = record(t).operand;
    Scalar s = Scalar::I64;
    if (wide(element))
        return complex_wide_initialize(x, t, init, handled);
    scalar_of(element, s);
    uint64_t size = a.size_of_type(element);
    Place real = {.address = x.at, .scalar = s, .align = x.align};
    auto second = [&]() {
        return Place{.address = b->offset(x.at, static_cast<int64_t>(size)),
                     .scalar = s,
                     .align = align_at(x.align, size)};
    };
    handled = true;
    switch (n.kind) {
    case SemanticNode::Kind::ComplexValue: {
        auto complex_value_node = n.as<SemanticNode::Kind::ComplexValue>();
        Value re = value(complex_value_node.real());
        if (!re)
            return false;
        Value im = value(complex_value_node.imaginary());
        if (!im)
            return false;
        b->store(real, re);
        b->store(second(), im);
        return true;
    }
    case SemanticNode::Kind::ComplexPart: {
        auto complex_part_node = n.as<SemanticNode::Kind::ComplexPart>();
        /* the conjugate */
        if (n.op != 2)
            return refuse("a complex value");
        Address from;
        if (!object_bytes(complex_part_node.operand(), from))
            return false;
        Value re =
            b->load({.address = from.at, .scalar = s, .align = from.align});
        Value im =
            b->load({.address = b->offset(from.at, static_cast<int64_t>(size)),
                     .scalar = s,
                     .align = align_at(from.align, size)});
        b->store(real, re);
        b->store(second(), b->negate(im));
        return true;
    }
    case SemanticNode::Kind::Binary:
        return complex_binary(x, t, n);
    case SemanticNode::Kind::Zero:
    case SemanticNode::Kind::Call:
    case SemanticNode::Kind::Comma:
    case SemanticNode::Kind::Conditional:
    case SemanticNode::Kind::DefaultArgument:
    case SemanticNode::Kind::DefaultMemberInitializer:
    case SemanticNode::Kind::VaArg:
        handled = false;
        return false;
    case SemanticNode::Kind::Conversion:
        if (n.conversion() == ConversionKind::LvalueToRvalue &&
            !node(n.as<SemanticNode::Kind::Conversion>().operand())
                 .type.cv()
                 .has(cv_volatile)) {
            handled = false;
            return false;
        }
        /* [conv.double] of each part: the operand evaluated once, as bytes */
        if (n.conversion() == ConversionKind::Floating &&
            complex(
                node(n.as<SemanticNode::Kind::Conversion>().operand()).type)) {
            SemanticIndex operand =
                n.as<SemanticNode::Kind::Conversion>().operand();
            QualifiedType source = record(node(operand).type).operand;
            Scalar from = Scalar::I64;
            if (!scalar_of(source, from))
                return refuse("a complex of a part that is not a scalar");
            uint64_t from_size = a.size_of_type(source);
            Address bytes;
            if (!object_bytes(operand, bytes))
                return false;
            Value re = b->load(
                {.address = bytes.at, .scalar = from, .align = bytes.align});
            Value im = b->load({.address = b->offset(
                                    bytes.at, static_cast<int64_t>(from_size)),
                                .scalar = from,
                                .align = align_at(bytes.align, from_size)});
            b->store(real, b->convert(re, from, s));
            b->store(second(), b->convert(im, from, s));
            return true;
        }
        return refuse("a conversion to a complex");
    default:
        return refuse("a complex value");
    }
}

bool Emitter::complex_binary(const Address &x, QualifiedType t,
                             const SemanticNode &n)
{
    QualifiedType element = record(t).operand;
    Scalar s = Scalar::I64;
    if (wide(element))
        return refuse("arithmetic on a complex long double");
    scalar_of(element, s);
    auto size = static_cast<int64_t>(a.size_of_type(element));
    /* each operand's real and imaginary part, the left first */
    std::array<Value, 4> parts;
    std::array<SemanticIndex, 2> operands = {n.children()[0], n.children()[1]};
    /* initializing an operand can add nodes, which moves n */
    auto written = static_cast<PreprocessingOpOrPunc>(n.op);
    for (size_t i = 0; i < 2; i++) {
        Address made = temporary_object(unqualified(t));
        if (!initialize(made, unqualified(t), operands[i]))
            return false;
        parts[2 * i] =
            b->load({.address = made.at, .scalar = s, .align = made.align});
        parts[2 * i + 1] = b->load(
            {.address = b->offset(made.at, size),
             .scalar = s,
             .align = align_at(made.align, static_cast<uint64_t>(size))});
    }
    Place real = {.address = x.at, .scalar = s, .align = x.align};
    Place imaginary = {.address = b->offset(x.at, size),
                       .scalar = s,
                       .align = align_at(x.align, static_cast<uint64_t>(size))};
    auto op = preprocessing_op_or_punc_primary(written);
    if (op == PreprocessingOpOrPunc::Plus ||
        op == PreprocessingOpOrPunc::Minus) {
        Binary k = Binary::Add;
        if (op == PreprocessingOpOrPunc::Minus)
            k = Binary::Sub;
        b->store(real, b->binary(k, parts[0], parts[2], true, false));
        b->store(imaginary, b->binary(k, parts[1], parts[3], true, false));
        return true;
    }
    if (op != PreprocessingOpOrPunc::Star && op != PreprocessingOpOrPunc::Slash)
        return refuse("a complex operator other than + - * /");
    /* clang calls the helper for a quotient, and for a product whose plain
       formula gives NaN in both parts; the helper's result is the same
       either way */
    bool single = s == Scalar::F32;
    Runtime h = Runtime::Muldc3;
    if (op == PreprocessingOpOrPunc::Star && single)
        h = Runtime::Mulsc3;
    else if (op == PreprocessingOpOrPunc::Slash && single)
        h = Runtime::Divsc3;
    else if (op == PreprocessingOpOrPunc::Slash)
        h = Runtime::Divdc3;
    std::array<::codegen::gen::Field, 2> fields = {
        ::codegen::gen::Field{.offset = 0, .scalar = s},
        ::codegen::gen::Field{.offset = static_cast<uint64_t>(size),
                              .scalar = s}};
    Passing returned;
    uint64_t total = a.size_of_type(t);
    bool in_memory = false;
    if (r.windows) {
        /* Windows x64: 8 bytes in rax, 16 through a pointer the caller gives
           (the helper's own convention, libvccrt's) */
        in_memory = total == 16;
        if (in_memory)
            returned = {.kind = Passing::Kind::Result,
                        .size = total,
                        .align = static_cast<uint32_t>(a.alignment_of_type(t))};
        else
            returned = {.kind = Passing::Kind::Registers,
                        .pieces = 1,
                        .classes = {vir::VirClassInt},
                        .size = total,
                        .align = static_cast<uint32_t>(a.alignment_of_type(t))};
    } else if (!::codegen::gen::classify(
                   r.target, fields.data(), 2, total,
                   static_cast<uint32_t>(a.alignment_of_type(t)), true,
                   returned) ||
               returned.kind != Passing::Kind::Registers)
        return refuse("a complex result the target returns in memory");
    Signature signature;
    if (r.windows)
        signature.microsoft();
    signature.result(returned);
    for (size_t i = 0; i < 4; i++)
        signature.parameter(s);
    Value callee = b->symbol_address(::codegen::gen::runtime_reference(h));
    std::array<Value, 5> pieces;
    if (in_memory) {
        /* (the pointer first, SPEC-vir.md 9.2: the result is built in x) */
        std::array<Value, 5> words = {x.at, parts[0], parts[1], parts[2],
                                      parts[3]};
        b->call(callee, signature, words.data(), 5, &returned, pieces.data());
        return true;
    }
    b->call(callee, signature, parts.data(), 4, &returned, pieces.data());
    b->store_pieces(returned, x.at, x.align, pieces.data());
    return true;
}

Value Emitter::increment(const SemanticNode &n, Place &p)
{
    auto increment_node = n.as<SemanticNode::Kind::Increment>();
    if (record(node(increment_node.operand()).type).kind == Type::Kind::Atomic)
        return atomic_increment(n, p);
    if (!place(increment_node.operand(), p))
        return {};
    if (p.scalar == Scalar::Bool)
        return refused("an increment of a bool");
    auto k = n.increment();
    Value old = b->load(p);
    bool down =
        k == IncrementKind::PreDecrement || k == IncrementKind::PostDecrement;
    if (p.scalar == Scalar::Ptr) {
        Value next = advance(old, node(increment_node.operand()).type,
                             b->integer(vir::Type::I32, 1), Scalar::I32, down);
        if (!next)
            return {};
        b->store(p, next);
        if (k == IncrementKind::PostIncrement ||
            k == IncrementKind::PostDecrement)
            return old;
        return next;
    }
    Value one;
    if (p.scalar == Scalar::F32 || p.scalar == Scalar::F64)
        one = b->floating(old.type, 1);
    else
        one = b->integer(old.type, 1);
    /* (a narrow type: the arithmetic in int, the result converted back) */
    Scalar computed = p.scalar;
    Value x = old;
    if (::codegen::gen::scalar_size(p.scalar) < 4) {
        computed = Scalar::I32;
        x = b->convert(old, p.scalar, computed);
        one = b->integer(vir::Type::I32, 1);
    }
    PreprocessingOpOrPunc op = PreprocessingOpOrPunc::Plus;
    if (k == IncrementKind::PreDecrement || k == IncrementKind::PostDecrement)
        op = PreprocessingOpOrPunc::Minus;
    Value next =
        b->convert(arithmetic(op, x, one, computed), computed, p.scalar);
    b->store(p, next);
    if (k == IncrementKind::PostIncrement || k == IncrementKind::PostDecrement)
        return old;
    /* (a bit-field holds the value truncated; a volatile one is read only
       where the program reads it) */
    if (p.width && !p.is_volatile)
        return b->load(p);
    return next;
}

bool Emitter::assignment(const SemanticNode &n, Place &p)
{
    auto assignment_node = n.as<SemanticNode::Kind::Assignment>();
    QualifiedType target = node(assignment_node.left()).type, to;
    Type::Kind k = record(target).kind;
    const SemanticNode &left = node(assignment_node.left());
    /* a bit-field member's initialization is a store of its bits */
    bool bits = left.kind == SemanticNode::Kind::Member &&
                a.entity_table[left.entity_b()].bit_field;
    auto assigned = preprocessing_op_or_punc_primary(n.operator_token());
    if (is_vector_kind(k) && target.cv().has(cv_volatile))
        return refuse("a volatile vector");
    if (volatile_wide(target) &&
        !(assignment_node.initializes() || assignment_node.member_store()) &&
        assigned == PreprocessingOpOrPunc::Equal) {
        /* [expr.ass]/1: the right operand first, then each word stored once
           as volatile ([dcl.type.cv]/5) */
        Address made = temporary_object(unqualified(target));
        if (!initialize(made, unqualified(target), assignment_node.right()))
            return false;
        Address x;
        if (!address_of(assignment_node.left(), x))
            return false;
        volatile_copy(x, made, a.size_of_type(target));
        p = {.address = x.at, .scalar = Scalar::I8, .align = x.align};
        return true;
    }
    if (volatile_wide(target) &&
        !(assignment_node.initializes() || assignment_node.member_store()))
        return refuse("a compound assignment to a volatile wide object");
    if (k == Type::Kind::Atomic &&
        !(assignment_node.initializes() || assignment_node.member_store()))
        return atomic_assignment(n, p);
    if (k == Type::Kind::Complex &&
        !(assignment_node.initializes() || assignment_node.member_store()) &&
        assigned != PreprocessingOpOrPunc::Equal)
        return refuse("a compound assignment to a complex");
    if (!(assignment_node.initializes() || assignment_node.member_store()) &&
        assigned != PreprocessingOpOrPunc::Equal &&
        (wide(target) || wide(assignment_node.computation()) ||
         wide(node(assignment_node.right()).type))) {
        if (bits)
            return refuse("a bit-field of an odd shape");
        return wide_compound(n, p);
    }
    if (is_vector_kind(k) &&
        !(assignment_node.initializes() || assignment_node.member_store()) &&
        assigned != PreprocessingOpOrPunc::Equal) {
        /* [expr.ass]/6: E1 op= E2, the right operand first (/1) */
        PreprocessingOpOrPunc base = assigned;
        if (!vector(target) || !compound_operator(assigned, base))
            return refuse("a compound assignment to a vector");
        Address from, x;
        QualifiedType from_type;
        if (!vector_side(assignment_node.right(), target, from, from_type) ||
            !address_of(assignment_node.left(), x))
            return false;
        Address made = temporary_object(target);
        if (!vector_apply(made, target, base, x, target, from, from_type))
            return false;
        copy_object(x, made, target);
        p = {.address = x.at, .scalar = Scalar::I8, .align = x.align};
        return true;
    }
    if (((assignment_node.initializes() || assignment_node.member_store()) &&
         !bits) ||
        referee_of(target, to) || in_memory(target) || k == Type::Kind::Array) {
        /* a member's initialization ([class.base.init]), or a class's
           trivial copy: the object at the left operand from the right */
        Address x;
        if (((assignment_node.initializes() ||
              assignment_node.member_store()) &&
             !bits) ||
            referee_of(target, to)) {
            if (!address_of(assignment_node.left(), x))
                return false;
            p = {.address = x.at, .scalar = Scalar::I8, .align = x.align};
            return initialize(x, target, assignment_node.right());
        }
        /* [abi:pod]: the object may be a base subobject whose tail
           padding holds a derived class's member: its data size only */
        SemanticIndex source = assignment_node.right();
        const SemanticNode &right = node(source);
        bool read = right.kind == SemanticNode::Kind::Conversion &&
                    right.conversion() == ConversionKind::LvalueToRvalue;
        if (read)
            source = right.as<SemanticNode::Kind::Conversion>().operand();
        /* [expr.ass]/1: the right operand first */
        Address from;
        if (node(source).category == ValueCategory::Prvalue) {
            /* [class.temporary]/2: the prvalue materialized, then copied
               (the list may read the object assigned) */
            if (!can_destroy_temporary(target))
                return refuse("a temporary with a destructor");
            from = temporary_object(target);
            if (!initialize(from, target, source))
                return false;
            temporary_made(target, from.at);
        } else if (!address_of(source, from)) {
            return false;
        } else if (read && k != Type::Kind::ClassType) {
            /* a built-in assignment's value, which the left operand may
               change; a class's copy reads through its reference later */
            Address held = temporary_object(target);
            copy_object(held, from, target);
            from = held;
        }
        if (!address_of(assignment_node.left(), x))
            return false;
        p = {.address = x.at, .scalar = Scalar::I8, .align = x.align};
        copy_object(x, from, target);
        return true;
    }
    Scalar right = Scalar::I64;
    if (!scalar_of(node(assignment_node.right()).type, right))
        return refuse("an assignment of a value that is not a scalar");
    /* [expr.ass]/1: the right operand is sequenced before the left */
    Value v = value(assignment_node.right());
    if (!v)
        return false;
    if (!place(assignment_node.left(), p))
        return false;
    auto op = preprocessing_op_or_punc_primary(n.operator_token());
    if (op == PreprocessingOpOrPunc::Equal) {
        b->store(p, v);
        return true;
    }
    if (p.scalar == Scalar::Ptr) {
        if (op != PreprocessingOpOrPunc::PlusEqual &&
            op != PreprocessingOpOrPunc::MinusEqual)
            return refuse("a compound assignment to a pointer");
        Value next = advance(b->load(p), node(assignment_node.left()).type, v,
                             right, op == PreprocessingOpOrPunc::MinusEqual);
        if (!next)
            return false;
        b->store(p, next);
        return true;
    }
    Scalar computation = Scalar::I64;
    if (!scalar_of(assignment_node.computation(), computation))
        return refuse("a compound assignment's computation type");
    PreprocessingOpOrPunc arithmetic_op = PreprocessingOpOrPunc::Plus;
    if (!compound_operator(op, arithmetic_op))
        return refuse("a compound assignment");
    Value x = b->convert(b->load(p), p.scalar, computation);
    bool shift = arithmetic_op == PreprocessingOpOrPunc::LessLess ||
                 arithmetic_op == PreprocessingOpOrPunc::GreaterGreater;
    if (shift)
        v = b->convert(v, right, computation);
    else if (right != computation)
        return refuse("a compound assignment's operand of another type");
    Value result = arithmetic(arithmetic_op, x, v, computation);
    if (!result)
        return false;
    /* [conv.bool]: a bool is the result compared with zero */
    if (p.scalar == Scalar::Bool)
        result = truth(result, computation);
    else
        result = b->convert(result, computation, p.scalar);
    b->store(p, result);
    return true;
}

} // namespace

/* the parameters forwarded as they came, so that no object is copied */
bool Emitter::build_thunk(vir::Function *f)
{
    const Entity &x = a.entity_table[r.function];
    Signature signature, called;
    Argument result;
    bool returns = false;
    OwnedArray<Argument> parameters, again;
    if (record(x.type).variadic)
        return refuse("a thunk of a variadic function");
    if (!signature_of(x.type, true, signature, result, returns, parameters) ||
        !signature_of(x.type, true, called, result, returns, again))
        return refuse(signature_reason);
    /* Apple's arm64: the destructor the thunk calls returns this, and so
       does the thunk */
    bool returns_this = r.synthesis.returns_this && structors_return_this();
    if (returns_this) {
        signature.result(Scalar::Ptr);
        called.result(Scalar::Ptr);
    }
    FunctionBuilder builder(f, r.target, r.symbol, signature, r.windows);
    b = builder;
    OwnedArray<Value> arguments;
    bool in_result = returns && result.aggregate &&
                     result.passing.kind == Passing::Kind::Result;
    if (in_result)
        arguments.append(b->result_pointer());
    size_t object = arguments.size();
    arguments.append(b->parameter(0, Scalar::Ptr));
    for (uint32_t i = 0; i < parameters.size(); i++) {
        const Argument &p = parameters[i];
        if (!p.aggregate || p.indirect) {
            arguments.append(b->parameter(i + 1, p.scalar));
        } else if (p.passing.kind == Passing::Kind::Registers) {
            for (uint32_t k = 0; k < p.passing.pieces; k++)
                arguments.append(
                    b->parameter_piece(i + 1, k, p.passing.classes[k]));
        } else {
            arguments.append(b->parameter(i + 1, Scalar::Ptr));
        }
    }
    Value self = arguments[object];
    Value adjusted = self;
    if (r.synthesis.adjustment)
        adjusted = b->offset(self, r.synthesis.adjustment);
    /* (a Microsoft vcall thunk's `vcall` is the slot it calls through, not an
       adjustment of this) */
    if (r.synthesis.vcall && !r.synthesis.through_table) {
        Value table =
            b->load({.address = self, .scalar = Scalar::Ptr, .align = 8});
        Value by = b->load({.address = b->offset(table, r.synthesis.vcall),
                            .scalar = Scalar::I64,
                            .align = 8});
        adjusted = b->offset(adjusted, by);
    }
    arguments[object] = adjusted;
    Value callee;
    if (r.synthesis.through_table) {
        /* (the table of the object itself: no adjustment) */
        Value table =
            b->load({.address = self, .scalar = Scalar::Ptr, .align = 8});
        callee = b->load({.address = b->offset(table, r.synthesis.vcall),
                          .scalar = Scalar::Ptr,
                          .align = 8});
    } else {
        callee = b->symbol_address(r.synthesis.target);
    }
    auto count = arguments.size();
    if (returns_this) {
        b->return_value(b->call(callee, called, arguments.data(), count,
                                Scalar::Ptr, true));
    } else if (returns && result.aggregate) {
        std::array<Value, 4> pieces;
        b->call(callee, called, arguments.data(), count, &result.passing,
                pieces.data());
        b->return_pieces(result.passing, pieces.data());
    } else {
        Value v = b->call(callee, called, arguments.data(), count,
                          result.scalar, returns);
        if (returns && r.synthesis.result_adjustment)
            return_adjusted(v, x.type);
        else if (returns)
            b->return_value(b->to_piece(v, result.scalar));
        else
            b->return_void();
    }
    if (!b->finish())
        return refuse("a VIR limit");
    return true;
}

/* a covariant thunk's return of v, the overrider's pointer or reference:
   the base's address in it; [class.virtual]/8's pointer may be null, which
   stays null */
void Emitter::return_adjusted(Value v, QualifiedType function)
{
    const struct Type &returned =
        a.type_table[record(function).operand.unqualified()];
    if (returned.kind == Type::Kind::Pointer) {
        Label adjust = b->label(), null = b->label();
        b->branch_if(truth(v, Scalar::Ptr), adjust, null);
        b->place(null);
        b->return_value(v);
        b->place(adjust);
    }
    b->return_value(b->offset(v, r.synthesis.result_adjustment));
}

bool Emitter::build_deleting(vir::Function *f)
{
    const Entity &x = a.entity_table[r.function];
    /* [expr.delete]/7: the storage of one that throws is released on the way
       out, by a pad */
    bool throwing = r.exceptions && !function_cannot_throw(x);
    Signature signature, one, released;
    signature.parameter(Scalar::Ptr);
    one.parameter(Scalar::Ptr);
    released.parameter(Scalar::Ptr);
    FunctionBuilder builder(f, r.target, r.symbol, signature, r.windows);
    b = builder;
    Value self = b->parameter(0, Scalar::Ptr);
    /* (declared as the destructor has it, its result not used) */
    if (structors_return_this())
        one.result(Scalar::Ptr);
    Label pad;
    if (throwing) {
        uint32_t personality = 0;
        if (!r.unit.eh_symbols(&personality, &begin_catch_symbol,
                               &terminate_symbol, &end_catch_symbol,
                               &rethrow_symbol))
            return refuse("a deleting destructor without exception symbols");
        b->personality(personality);
        pad = b->label();
        b->unwind_to(pad);
    }
    b->call(b->symbol_address(r.synthesis.target), one, &self, 1, Scalar::Ptr,
            structors_return_this());
    if (throwing)
        b->unwind_to({});
    std::array<Value, 2> arguments = {self, {}};
    uint32_t count = 1;
    if (r.synthesis.sized) {
        released.parameter(Scalar::U64);
        arguments[1] = word(r.synthesis.size);
        count = 2;
    }
    b->call(b->symbol_address(r.synthesis.deallocation), released,
            arguments.data(), count, Scalar::Ptr, false);
    b->return_void();
    if (throwing) {
        Value exception = b->landing_pad(pad, false);
        b->call(b->symbol_address(r.synthesis.deallocation), released,
                arguments.data(), count, Scalar::Ptr, false);
        b->resume(exception);
    }
    if (!b->finish())
        return refuse("a VIR limit");
    return true;
}

bool Emitter::build_calls(vir::Function *f)
{
    Signature signature, none;
    FunctionBuilder builder(f, r.target, r.symbol, signature, r.windows);
    b = builder;
    Label done = b->label();
    if (r.synthesis.guard) {
        Place guard = {
            .address = b->thread_address(r.synthesis.guard, r.synthesis.model),
            .scalar = Scalar::U8,
            .align = 1};
        Label first = b->label();
        b->branch_if(truth(b->load(guard), Scalar::U8), done, first);
        b->place(first);
        b->store(guard, b->integer(vir::Type::I32, 1));
    }
    for (uint32_t called : r.synthesis.calls)
        b->call(b->symbol_address(called), none, Scalar::Ptr, false);
    b->branch(done);
    b->place(done);
    b->return_void();
    if (!b->finish())
        return refuse("a VIR limit");
    return true;
}

bool Emitter::build_destroy_array(vir::Function *f)
{
    Signature signature;
    FunctionBuilder builder(f, r.target, r.symbol, signature, r.windows);
    b = builder;
    Value first;
    if (r.synthesis.per_thread)
        first = b->thread_address(r.synthesis.object, r.synthesis.model);
    else
        first = b->symbol_address(r.synthesis.object);
    cleanups.append({.object = first,
                     .destructor = r.synthesis.destructor,
                     .count = r.synthesis.count,
                     .step = r.synthesis.size});
    if (!leave(0, true))
        return false;
    b->return_void();
    if (!emit_pads())
        return false;
    if (!b->finish())
        return refuse("a VIR limit");
    return true;
}

bool Emitter::build_thread_wrapper(vir::Function *f)
{
    Signature signature, none;
    signature.result(Scalar::Ptr);
    FunctionBuilder builder(f, r.target, r.symbol, signature, r.windows);
    b = builder;
    if (r.synthesis.target) {
        Value init = b->symbol_address(r.synthesis.target);
        Label done = b->label();
        if (r.synthesis.weak) {
            Label there = b->label();
            b->branch_if(truth(init, Scalar::Ptr), there, done);
            b->place(there);
        }
        b->call(init, none, Scalar::Ptr, false);
        b->branch(done);
        b->place(done);
    }
    Value object = b->thread_address(r.synthesis.object, r.synthesis.model);
    if (r.synthesis.reference)
        object =
            b->load({.address = object, .scalar = Scalar::Ptr, .align = 8});
    b->return_value(b->to_piece(object, Scalar::Ptr));
    if (!b->finish())
        return refuse("a VIR limit");
    return true;
}

bool Emitter::build_initializer(vir::Function *f)
{
    const Entity &x = a.entity_table[r.function];
    SemanticIndex init = x.definition;
    QualifiedType element, referee;
    EntityIndex destructor = a.index_of(a.element_destructor(x.type, element));
    bool constant = r.synthesis.constant;
    Type::Kind k = record(x.type).kind;
    Scalar s = Scalar::I64;
    bool reference = referee_of(x.type, referee);
    bool object_like = in_memory(x.type) || k == Type::Kind::Array;
    if (!constant && !reference && !object_like && !scalar_of(x.type, s))
        return refuse("a static of this type with dynamic initialization");
    StaticGuard g;
    SymbolIndex object_symbol = r.unit.symbol_of(r.function);
    if (!guard_of(r.function, &g) || !object_symbol)
        return refuse("a static without a symbol");
    Signature signature;
    FunctionBuilder builder(f, r.target, r.symbol, signature, r.windows);
    b = builder;
    static_root = init;
    Label entry, start;
    open_entry(entry, start);
    Label done = b->label();
    if (r.synthesis.guard) {
        Place guard = {.address = b->symbol_address(r.synthesis.guard),
                       .scalar = Scalar::I64,
                       .align = 8};
        Label first = b->label();
        b->branch_if(truth(b->load(guard), Scalar::I64), done, first);
        b->place(first);
        b->store(guard, word(1));
    }
    Value object;
    if (r.synthesis.per_thread)
        object = b->thread_address(object_symbol.index, r.synthesis.model);
    else
        object = b->symbol_address(object_symbol.index);
    if (!static_object(r.function, init, g, object, {}, constant, destructor,
                       s))
        return false;
    b->branch(done);
    b->place(done);
    b->return_void();
    return finish_function(entry, start);
}

bool build_function(const FunctionRequest &request, vir::Function *f,
                    const char **why)
{
    if (request.synthesis.kind == Synthesis::Kind::Calls ||
        request.synthesis.kind == Synthesis::Kind::Initialize ||
        request.synthesis.kind == Synthesis::Kind::DestroyArray ||
        request.synthesis.kind == Synthesis::Kind::ThreadWrapper) {
        auto synthesize = [&](Emitter &e) {
            if (request.synthesis.kind == Synthesis::Kind::Calls)
                return e.build_calls(f);
            if (request.synthesis.kind == Synthesis::Kind::DestroyArray)
                return e.build_destroy_array(f);
            if (request.synthesis.kind == Synthesis::Kind::ThreadWrapper)
                return e.build_thread_wrapper(f);
            return e.build_initializer(f);
        };
        Emitter e(request, false);
        bool built = synthesize(e);
        *why = e.why;
        if (built && e.needs_flags) {
            /* (built again, with the conditional temporaries' flags
               cleared at entry; the first build's debug events dropped) */
            request.named_blocks.debug_events.clear();
            Emitter again(request, true);
            built = synthesize(again);
            *why = again.why;
        }
        return built;
    }
    if (request.synthesis.kind == Synthesis::Kind::Deleting) {
        Emitter e(request, false);
        bool built = e.build_deleting(f);
        *why = e.why;
        return built;
    }
    if (request.synthesis.kind == Synthesis::Kind::Thunk) {
        Emitter e(request, false);
        bool built = e.build_thunk(f);
        *why = e.why;
        return built;
    }
    {
        Emitter e(request, false);
        bool built = e.build(f);
        *why = e.why;
        if (!built || !e.needs_flags) {
            e.protector_facts(request.named_blocks);
            return built;
        }
    }
    request.named_blocks.debug_events.clear();
    Emitter again(request, true);
    bool built = again.build(f);
    *why = again.why;
    again.protector_facts(request.named_blocks);
    return built;
}

} // namespace cplusplus::codegen
