/*
 * debug-frame.cpp: -g -O0: where each named local and parameter of a function is.  The walker
 * notes them as it gives them frame slots; VIR's lowerings move them to their own slots
 * (virbuild_debug_locals_place); the frame's rewrite of the records fixes the register they are
 * offsets from.  debug-unit.cpp writes them.
 */
module;

#include <algorithm>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "common/literal.h"

module codegen;

import :internal;

extern "C++" {

namespace codegen
{

void codegen_debug_local_add(CodegenContext *e, uint32_t s, int64_t offset,
                             bool is_placed, bool is_indirect)
{
    /* (C++'s this has no name in its symbol, only for -g; at -O1 and up for the VIR builder's
       debug values, PLAN-debuginfo D5b) */
    if (!e->unit->options->debug ||
        (!e->compile_context->syms[s].name &&
         !codegen_symbol_attributes(e->compile_context, s)->debug_name))
        return;
    CodegenDebugLocal *l = &e->debug_locals.emplace_back();

    l->symbol = s;
    l->offset = offset;
    l->is_placed = is_placed;
    l->is_indirect = is_indirect;
    l->is_variable = false;
    l->scope = e->debug_scope_current;
    l->slot_limit = 0;
    l->variable = 0;
    l->next_in_scope = 0;
    if (l->scope) {
        l->next_in_scope = e->debug_scopes[l->scope - 1].locals;
        e->debug_scopes[l->scope - 1].locals = e->debug_locals.size();
    }
    for (uint32_t k = l->scope; k; k = e->debug_scopes[k - 1].parent)
        e->debug_scopes[k - 1].has_objects = true;
    if (e->unit->options->opt)
        codegen::debug_local_declared(e, e->debug_locals.size() - 1);
}

/* the frame's ranges by symbol and place, those that meet at one record joined: a run that
   ends where the next block's starts, the same location (rows of one record are one address) */
static void debug_ranges_join(const CodegenContext *e, CodegenDebugFrame *f)
{
    uint32_t marks = 0, n = 0;

    for (const auto &r : e->debug_rows)
        marks = std::max(marks, r.mark);
    auto *record = static_cast<uint32_t *>(malloc((marks + 1) * 4ull));

    if (!record)
        common::out_of_memory();
    for (const auto &r : e->debug_rows)
        if (r.mark)
            record[r.mark - 1] = r.record_index;
    std::sort(
        f->ranges, f->ranges + f->range_count,
        [record](const codegen::DebugRange &x, const codegen::DebugRange &y) {
            if (x.symbol != y.symbol)
                return x.symbol < y.symbol;
            if (x.is_from_entry != y.is_from_entry)
                return x.is_from_entry;
            if (record[x.start] != record[y.start])
                return record[x.start] < record[y.start];
            return x.start < y.start;
        });
    for (uint32_t i = 0; i < f->range_count; i++) {
        const codegen::DebugRange &r = f->ranges[i];

        if (!r.is_from_entry && record[r.start] == record[r.end])
            continue; /* (empty) */
        if (n) {
            codegen::DebugRange &last = f->ranges[n - 1];

            uint32_t between = record[last.end];

            while (e->debug_record_is_empty && between < record[r.start] &&
                   e->debug_record_is_empty(e, between))
                between++;
            if (last.symbol == r.symbol && last.kind == r.kind &&
                last.reg == r.reg && last.value == r.value &&
                between == record[r.start]) {
                last.end = r.end;
                continue;
            }
        }
        f->ranges[n++] = r;
    }
    f->range_count = n;
    free(record);
}

void codegen_debug_frame_store(CodegenContext *e, uint32_t function,
                               int frame_register, int64_t delta,
                               int incoming_register)
{
    CodegenDebugFrame **slot = nullptr;
    CodegenDebugFrame *f = nullptr;

    if (!e->unit->debug_frames)
        return;
    slot = &e->unit->debug_frames[function];
    if (*slot)
        free((*slot)->scopes);
    free(*slot);
    f = static_cast<CodegenDebugFrame *>(
        malloc(sizeof *f + e->debug_locals.size() * sizeof *f->locals));
    if (!f)
        common::out_of_memory();
    f->frame_register = static_cast<uint8_t>(frame_register);
    f->ranges = nullptr;
    f->range_count = 0;
    f->count = 0;
    f->scope_count = 0;
    f->scopes = nullptr; /* (codegen_debug_scopes_store, after the printing) */
    for (const auto &debug_local : e->debug_locals) {
        CodegenDebugLocal l = debug_local;

        /* (where its ranges say, or in no place a debugger is told of, as a
           coroutine's in its frame: still described) */
        if (!l.is_placed) {
            f->locals[f->count++] = l;
            continue;
        }
        l.base_register = 0;
        /* (a parameter left above a realigned frame: from the register the
           caller's stack is reached by, unmoved) */
        if (incoming_register && l.offset >= 0)
            l.base_register = static_cast<uint8_t>(incoming_register);
        else
            l.offset += delta;
        f->locals[f->count++] = l;
    }
    if (!e->debug_ranges.empty()) {
        f->ranges = static_cast<codegen::DebugRange *>(
            malloc(e->debug_ranges.size() * sizeof *f->ranges));
        if (!f->ranges)
            common::out_of_memory();
        for (const auto &r : e->debug_ranges) {
            codegen::DebugRange q = r;

            if (q.kind == codegen::DebugRangeKind::Frame) {
                /* (no frame base to write it from: a frame from sp, or what is left above a
                   realigned one) */
                if (frame_register == CODEGEN_DEBUG_NO_FRAME_BASE ||
                    (incoming_register && q.value >= 0))
                    continue;
                q.value += delta;
            }
            f->ranges[f->range_count++] = q;
        }
        codegen::debug_ranges_join(e, f);
    }
    e->debug_ranges.clear(); /* (this function's: the next one makes its own) */
    *slot = f;
}

void debug_range_add(CodegenContext *e, const codegen::DebugRange &r)
{
    e->debug_ranges.push_back(r);
}

void codegen_debug_context_free(CodegenContext *e)
{
    e->debug_rows.release();
    e->debug_locals.release();
    e->debug_ranges.release();
    e->debug_scopes.release();
    e->debug_positions.release();
    e->debug_inlines.release();
    e->debug_inline_locations.release();
}

/* a function the front end built to VIR: its parameters, blocks and locals
   as the walker would have noted them, from the AST */
static void debug_prebuilt_statement(CodegenContext *e, uint32_t n,
                                     uint32_t function);

/* the operands of a node that is no statement, for the statement
   expressions in them and their locals */
static void debug_prebuilt_operands(CodegenContext *e, const cc::Node *x,
                                    uint32_t function)
{
    cc::Unit *c = e->compile_context;
    auto visit = [&](uint32_t n) { debug_prebuilt_statement(e, n, function); };

    switch (x->op) {
    case cc::AstNodeKind::Call:
        visit(x->a);
        [[fallthrough]];
    case cc::AstNodeKind::Builtin:
        for (uint32_t i = 0; i < x->c; i++)
            visit(c->lists[x->b + i]);
        break;
    case cc::AstNodeKind::Initializer:
        for (uint32_t i = 0; i < x->c; i++)
            if (x->aux == 1)
                visit(c->lists[x->b + 3 * i + 2]);
            else
                visit(c->lists[x->b + i]);
        break;
    case cc::AstNodeKind::Conditional:
        visit(x->a);
        visit(x->b);
        visit(x->c);
        break;
    case cc::AstNodeKind::Index:
    case cc::AstNodeKind::Binary:
    case cc::AstNodeKind::LogicalAnd:
    case cc::AstNodeKind::LogicalOr:
    case cc::AstNodeKind::Assign:
    case cc::AstNodeKind::Comma:
    case cc::AstNodeKind::Complex:
    case cc::AstNodeKind::CallInto:
        visit(x->a);
        visit(x->b);
        break;
    case cc::AstNodeKind::Member:
    case cc::AstNodeKind::Unary:
    case cc::AstNodeKind::Cast:
    case cc::AstNodeKind::Address:
    case cc::AstNodeKind::Dereference:
    case cc::AstNodeKind::PreIncrement:
    case cc::AstNodeKind::PreDecrement:
    case cc::AstNodeKind::PostIncrement:
    case cc::AstNodeKind::PostDecrement:
    case cc::AstNodeKind::StatementExpression:
    case cc::AstNodeKind::CompoundLiteral:
    case cc::AstNodeKind::VaArg:
        visit(x->a);
        break;
    default:
        break;
    }
}

static void debug_prebuilt_statement(CodegenContext *e, uint32_t n,
                                     uint32_t function)
{
    cc::Unit *c = e->compile_context;

    if (!n)
        return;
    const cc::Node *x = &c->nodes[n];

    if (x->op < cc::AstNodeKind::Block) {
        /* (C's lowering has the place of each expression) */
        codegen_debug_position_add(e, x->loc);
        debug_prebuilt_operands(e, x, function);
        return;
    }
    uint32_t scope = codegen_debug_statement_enter(e, n, function);

    switch (x->op) {
    case cc::AstNodeKind::Declaration: {
        const cc::Sym *y = &c->syms[x->a];

        if (codegen_symbol_is_local_variable(c, x->a) &&
            y->kind == cc::AstSymbolKind::Variable)
            codegen_debug_local_add(e, x->a, 0, false, false);
        if (y->sc != cc::AstStorageClass::Static &&
            y->sc != cc::AstStorageClass::Extern)
            debug_prebuilt_statement(e, x->b, function);
        break;
    }
    case cc::AstNodeKind::Block:
        for (uint32_t i = 0; i < x->c; i++)
            debug_prebuilt_statement(e, c->lists[x->b + i], function);
        break;
    case cc::AstNodeKind::Expression:
    case cc::AstNodeKind::GotoIndirect:
    case cc::AstNodeKind::Return:
        debug_prebuilt_statement(e, x->a, function);
        break;
    case cc::AstNodeKind::If:
        debug_prebuilt_statement(e, x->a, function);
        debug_prebuilt_statement(e, x->b, function);
        debug_prebuilt_statement(e, x->c, function);
        break;
    case cc::AstNodeKind::While:
    case cc::AstNodeKind::Do:
    case cc::AstNodeKind::Switch:
        debug_prebuilt_statement(e, x->a, function);
        debug_prebuilt_statement(e, x->b, function);
        break;
    case cc::AstNodeKind::For:
        /* (C11 6.8.5p5: the loop is a block, whose variables are what its first part declares) */
        if (const cc::Node &first = c->nodes[x->a];
            x->a && first.op == cc::AstNodeKind::Block) {
            codegen_debug_scope_open(e);
            for (uint32_t i = 0; i < first.c; i++)
                debug_prebuilt_statement(e, c->lists[first.b + i], function);
        } else {
            debug_prebuilt_statement(e, x->a, function);
        }
        debug_prebuilt_statement(e, x->b, function);
        debug_prebuilt_statement(e, c->lists[x->c], function);
        debug_prebuilt_statement(e, c->lists[x->c + 1], function);
        break;
    case cc::AstNodeKind::Label:
    case cc::AstNodeKind::Case:
    case cc::AstNodeKind::Default:
        debug_prebuilt_statement(e, x->c, function);
        break;
    default:
        break;
    }
    /* (not codegen_debug_statement_leave: the builder noted no values) */
    e->debug_scope_current = scope;
}

/* the events the direct builder noted for the function, in place of its C
   body's walk (the same calls, in the same order) */
static void debug_prebuilt_replay(CodegenContext *e, const uint32_t *events,
                                  uint32_t count)
{

    for (uint32_t i = 0; i < count; i++) {
        uint32_t kind = events[i] >> 28, payload = events[i] & 0x0fffffffu;
        switch (kind) {
        case gen::debug_event::Enter:
            codegen_debug_scope_open(e);
            break;
        case gen::debug_event::Leave:
            e->debug_scope_current =
                e->debug_scopes[e->debug_scope_current - 1].parent;
            break;
        case gen::debug_event::Local:
            codegen_debug_local_add(e, payload, 0, false, false);
            break;
        case gen::debug_event::Position:
            codegen_debug_position_add(e, payload);
            break;
        }
    }
}

void debug_prebuilt_locals(CodegenContext *e, uint32_t function)
{
    cc::Unit *c = e->compile_context;
    SymbolInfo y = SymbolInfo::of(c, function, false);

    codegen_debug_function_begin(e);
    uint32_t count = 0;
    const uint32_t *events = nullptr;
    if (c->prebuilt_functions)
        events = c->prebuilt_functions->debug_events(function, count);
    if (events && e->unit->debug_frames) {
        bool reachable = e->is_reachable;

        e->is_reachable = false;
        debug_prebuilt_replay(e, events, count);
        e->is_reachable = reachable;
        return;
    }
    if (!e->unit->debug_frames || !y.has_body)
        return;
    bool reachable = e->is_reachable;

    e->is_reachable = false; /* (no pre-IR block to note a value in) */
    for (uint32_t i = 0; i < y.parameter_count(c); i++)
        codegen_debug_local_add(e, y.parameter(c, i), 0, false, false);
    debug_prebuilt_statement(e, y.body, function);
    e->is_reachable = reachable;
}

void codegen_debug_function_begin(CodegenContext *e)
{
    e->debug_locals.clear();
    e->debug_scopes.clear();
    e->debug_scope_current = 0;
    e->debug_positions.clear();
    e->debug_inlines.clear();
    e->debug_inline_current = 0;
    e->debug_inline_locations.clear();
}

uint32_t debug_inline_enter(CodegenContext *e, uint32_t function,
                            uint32_t call_location)
{
    uint32_t outer = e->debug_inline_current;

    if (!e->unit->debug_inline_trees)
        return outer;
    e->debug_inlines.push_back({.parent = outer,
                                .function = function,
                                .call_location = call_location});
    e->debug_inline_current = e->debug_inlines.size();
    return outer;
}

void debug_inline_leave(CodegenContext *e, uint32_t outer)
{
    e->debug_inline_current = outer;
}

uint32_t debug_location_encode(CodegenContext *e, uint32_t location)
{
    uint32_t n = e->debug_inline_locations.size();

    /* (a location id that would read as an encoded one keeps no call) */
    if (!e->debug_inline_current || location >= debug_inline_location)
        return location;
    if (n && e->debug_inline_locations[n - 1].location == location &&
        e->debug_inline_locations[n - 1].inline_call == e->debug_inline_current)
        return debug_inline_location | (n - 1);
    if (n >= ~debug_inline_location)
        return location;
    e->debug_inline_locations.push_back(
        {.location = location, .inline_call = e->debug_inline_current});
    return debug_inline_location | n;
}

uint32_t debug_location_decode(const CodegenContext *e, uint32_t *location)
{
    uint32_t k = *location & ~debug_inline_location;

    if ((*location & debug_inline_location) != debug_inline_location ||
        k >= e->debug_inline_locations.size())
        return 0;
    *location = e->debug_inline_locations[k].location;
    return e->debug_inline_locations[k].inline_call;
}

uint32_t instruction_location(const CodegenContext *e, const vir::Function &f,
                              const vir::Insn *in)
{
    const auto v = static_cast<uint32_t>(in - f.insns);
    uint32_t location = 0;
    for (const vir::Location &run :
         common::vspan(f.locations, f.location_count)) {
        if (run.first > v)
            break;
        location = run.source_location;
    }
    debug_location_decode(e, &location);
    return location;
}

/* a new block scope, current, inside the current one */
void codegen_debug_scope_open(CodegenContext *e)
{
    uint32_t outer = e->debug_scope_current;

    e->debug_scopes.push_back(
        VCC_LITERAL(CodegenDebugScope, outer, 0, 0, false, false, 0));
    e->debug_scope_current = e->debug_scopes.size();
}

/* a statement's location, noted in the current block */
void codegen_debug_position_add(CodegenContext *e, uint32_t location)
{
    if (!e->debug_scope_current)
        return;
    e->debug_positions.push_back(
        VCC_LITERAL(CodegenDebugPosition, e->debug_scope_current, location));
}

uint32_t codegen_debug_statement_enter(CodegenContext *e, uint32_t n,
                                       uint32_t function)
{
    cc::Unit *c = e->compile_context;
    uint32_t outer = e->debug_scope_current;

    if (!e->unit->debug_frames || !n)
        return outer;
    if (c->nodes[n].op == cc::AstNodeKind::Block) {
        if (n == c->syms[function].body)
            return outer;
        codegen_debug_scope_open(e);
        return outer;
    }
    if (!outer)
        return outer;
    codegen_debug_position_add(e, c->nodes[n].loc);
    return outer;
}

void codegen_debug_statement_leave(CodegenContext *e, uint32_t scope)
{
    /* (-O1 and up: the blocks left end their variables' values, PLAN-debuginfo D5d) */
    if (e->unit->options->opt)
        for (uint32_t k = e->debug_scope_current; k && k != scope;
             k = e->debug_scopes[k - 1].parent)
            codegen::debug_scope_values_end(e, k);
    e->debug_scope_current = scope;
}

void codegen_debug_row_append(CodegenContext *e, common::Buffer *b,
                              uint32_t function, uint32_t row)
{
    const struct CodegenDebugRow *r = &e->debug_rows[row];
    const char *end = "";

    uint32_t first =
        0; /* (marks and rows not printed may be before the first one) */

    while (first < row && !codegen::debug_row_is_printed(e, first))
        first++;
    if (first == row)
        end = " prologue_end";
    common::buffer_format_append(b, "\t.loc\t%u %u %u%s\n", r->file, r->line,
                                 r->column, end);
    if ((e->unit->debug_frames && !e->debug_scopes.empty()) ||
        (e->unit->debug_inline_trees && !e->debug_inlines.empty()))
        common::buffer_format_append(b, ".Ldbg_r%u_%u:\n", function, row);
}

/* a noted position as the line rows have it */
struct DebugPlace {
    uint32_t file, line, column, scope;
};

/* whether x is before y by file, line and column (the scope is not part of
   the place) */
static bool debug_place_before(const DebugPlace &x, const DebugPlace &y)
{
    if (x.file != y.file)
        return x.file < y.file;
    if (x.line != y.line)
        return x.line < y.line;
    return x.column < y.column;
}

/* a ranged block as the sibling check orders them */
struct DebugSpan {
    uint32_t parent, first_row, scope;
};

/* whether x sorts before y: by parent, first row, then scope */
static bool debug_span_before(const DebugSpan &x, const DebugSpan &y)
{
    if (x.parent != y.parent)
        return x.parent < y.parent;
    if (x.first_row != y.first_row)
        return x.first_row < y.first_row;
    return x.scope < y.scope;
}

/* a block whose span meets a sibling's (code moved, or one place on two
   blocks' lines) is not told apart: its objects go to the block around */
static bool debug_scopes_separate_once(CodegenDebugScope *scopes, uint32_t n)
{
    auto *spans = static_cast<DebugSpan *>(
        malloc((static_cast<size_t>(n) + 1) * sizeof(DebugSpan)));
    uint32_t count = 0, reaching = 0;
    bool dropped = false;

    if (!spans)
        common::out_of_memory();
    for (uint32_t i = 1; i <= n; i++)
        if (scopes[i].is_ranged) {
            /* (the block its entry would be in) */
            uint32_t in = scopes[i].parent;

            while (in && !scopes[in].is_ranged)
                in = scopes[in].parent;
            spans[count++] = VCC_LITERAL(DebugSpan, in, scopes[i].first_row, i);
        }
    std::sort(spans, spans + count, debug_span_before);
    /* reaching: the sibling so far whose span ends last */
    for (uint32_t i = 1; i < count; i++) {
        if (spans[i].parent != spans[reaching].parent) {
            reaching = i;
            continue;
        }
        CodegenDebugScope *before = &scopes[spans[reaching].scope];
        CodegenDebugScope *here = &scopes[spans[i].scope];

        if (here->first_row < before->end_row) {
            here->is_ranged = before->is_ranged = false;
            dropped = true;
        }
        if (here->end_row > before->end_row)
            reaching = i;
    }
    free(spans);
    return dropped;
}

/* (dropping a block gives its own blocks new siblings: again until none
   meet) */
static void debug_scopes_separate(CodegenDebugScope *scopes, uint32_t n)
{
    while (debug_scopes_separate_once(scopes, n))
        ;
}

/* the inlined calls with the rows each spans (its own and its calls'), for
   the unit's DW_TAG_inlined_subroutine entries */
static void debug_inlines_store(CodegenContext *e, uint32_t function)
{
    codegen::DebugInlineTree **slot = &e->unit->debug_inline_trees[function];
    uint32_t n = e->debug_inlines.size(), total = 0;

    if (*slot) {
        free((*slot)->nodes);
        free((*slot)->ranges);
        free(*slot);
        *slot = nullptr;
    }
    if (!n)
        return;
    auto *t = static_cast<codegen::DebugInlineTree *>(malloc(sizeof **slot));
    auto *nodes = static_cast<codegen::DebugInlineNode *>(
        calloc(static_cast<size_t>(n) + 1, sizeof(codegen::DebugInlineNode)));
    if (!t || !nodes)
        common::out_of_memory();
    /* (each printed row once per call around it: an upper bound) */
    for (uint32_t r = 0; r < e->debug_rows.size(); r++)
        if (codegen::debug_row_is_printed(e, r))
            for (uint32_t k = e->debug_rows[r].inline_call; k;
                 k = e->debug_inlines[k - 1].parent)
                nodes[k].range_count++;
    for (uint32_t k = 1; k <= n; k++) {
        const codegen::DebugInline *call = &e->debug_inlines[k - 1];
        codegen::DebugInlineNode *node = &nodes[k];

        node->first_range = total;
        total += node->range_count;
        node->range_count = 0;
        node->parent = call->parent;
        node->function = call->function;
        if (!codegen_debug_location_get(e, call->call_location,
                                        &node->call_file, &node->call_line,
                                        &node->call_column))
            node->call_file = node->call_line = node->call_column = 0;
    }
    auto *ranges = static_cast<uint32_t *>(
        malloc((2 * static_cast<size_t>(total) + 1) * sizeof(uint32_t)));
    if (!ranges)
        common::out_of_memory();
    for (uint32_t r = 0; r < e->debug_rows.size(); r++) {
        uint32_t next = r + 1;

        if (!codegen::debug_row_is_printed(e, r))
            continue;
        while (next < e->debug_rows.size() &&
               !codegen::debug_row_is_printed(e, next))
            next++;
        if (next == e->debug_rows.size())
            next = UINT32_MAX;
        for (uint32_t k = e->debug_rows[r].inline_call; k;
             k = e->debug_inlines[k - 1].parent) {
            codegen::DebugInlineNode *node = &nodes[k];
            uint32_t *at = &ranges[2 * node->first_range];

            if (node->range_count && at[2 * node->range_count - 1] == r) {
                at[2 * node->range_count - 1] = next; /* (it goes on) */
                continue;
            }
            at[2 * node->range_count] = r;
            at[2 * node->range_count + 1] = next;
            node->range_count++;
        }
    }
    *t = {.count = n, .nodes = nodes, .ranges = ranges};
    *slot = t;
}

void codegen_debug_scopes_store(CodegenContext *e, uint32_t function)
{
    if (e->unit->debug_inline_trees)
        codegen::debug_inlines_store(e, function);

    CodegenDebugFrame *f = nullptr;
    CodegenDebugScope *scopes = nullptr;
    DebugPlace *places = nullptr;
    uint32_t count = 0, n = e->debug_scopes.size();

    if (!e->unit->debug_frames || !n)
        return;
    f = e->unit->debug_frames[function];
    if (!f)
        return;
    places = static_cast<DebugPlace *>(malloc(
        (static_cast<size_t>(e->debug_positions.size()) + 1) * sizeof *places));
    scopes = static_cast<CodegenDebugScope *>(
        malloc((static_cast<size_t>(n) + 1) * sizeof *scopes));
    if (!places || !scopes)
        common::out_of_memory();
    memcpy(scopes + 1, e->debug_scopes.data(),
           static_cast<size_t>(n) * sizeof *scopes);
    scopes[0] = VCC_LITERAL(CodegenDebugScope, 0, 0, 0, false, false, 0);
    for (uint32_t i = 0; i < e->debug_positions.size(); i++) {
        DebugPlace *p = &places[count];

        if (codegen_debug_location_get(e, e->debug_positions[i].location,
                                       &p->file, &p->line, &p->column)) {
            p->scope = e->debug_positions[i].scope;
            count++;
        }
    }
    std::sort(places, places + count, debug_place_before);
    for (uint32_t r = 0; r < e->debug_rows.size(); r++) {
        DebugPlace key = {.file = e->debug_rows[r].file,
                          .line = e->debug_rows[r].line,
                          .column = e->debug_rows[r].column,
                          .scope = 0};
        uint32_t next = r + 1;

        if (!codegen::debug_row_is_printed(e, r))
            continue;
        while (next < e->debug_rows.size() &&
               !codegen::debug_row_is_printed(e, next))
            next++;
        if (next == e->debug_rows.size())
            next = UINT32_MAX;
        auto [first, last] =
            std::equal_range(places, places + count, key, debug_place_before);
        for (const DebugPlace &place : common::vspan(first, last - first))
            for (uint32_t k = place.scope; k; k = scopes[k].parent) {
                if (!scopes[k].is_ranged) {
                    scopes[k].is_ranged = true;
                    scopes[k].first_row = r;
                }
                scopes[k].end_row = next;
            }
    }
    debug_scopes_separate(scopes, n);
    free(places);
    f->scopes = scopes;
    f->scope_count = n;
}
} // namespace codegen

} // extern "C++"
