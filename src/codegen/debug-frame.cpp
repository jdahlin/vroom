/*
 * debug-frame.cpp: -g -O0: where each named local and parameter of a function is.  The walker
 * notes them as it gives them frame slots; VIR's lowerings move them to their own slots
 * (virbuild_debug_locals_place); the frame's rewrite of the records fixes the register they are
 * offsets from.  debug-unit.cpp writes them.
 */
#include "codegen-internal.h"
#include "common/span.h"

VPRIV void codegen_debug_local_add(codegen_context *e, uint32_t s,
                                   int64_t offset, bool is_placed,
                                   bool is_indirect)
{
    /* (C++'s this has no name in its symbol, only for -g) */
    if (!e->unit->debug_frames ||
        (!e->compile_context->syms[s].name &&
         !codegen_symbol_attributes(e->compile_context, s)->debug_name))
        return;
    if (e->debug_local_count == e->debug_local_capacity) {
        e->debug_local_capacity = 2 * e->debug_local_capacity + 32;
        e->debug_locals = static_cast<codegen_debug_local *>(
            realloc(e->debug_locals,
                    e->debug_local_capacity * sizeof *e->debug_locals));
        if (!e->debug_locals)
            common::out_of_memory();
    }
    codegen_debug_local *l = &e->debug_locals[e->debug_local_count++];

    l->symbol = s;
    l->offset = offset;
    l->is_placed = is_placed;
    l->is_indirect = is_indirect;
    l->scope = e->debug_scope_current;
    l->slot_limit = 0;
    for (uint32_t k = l->scope; k; k = e->debug_scopes[k].parent)
        e->debug_scopes[k].has_objects = true;
}

VPRIV void codegen_debug_frame_store(codegen_context *e, uint32_t function,
                                     int frame_register, int64_t delta,
                                     int incoming_register)
{
    codegen_debug_frame **slot;
    codegen_debug_frame *f;

    if (!e->unit->debug_frames)
        return;
    slot = &e->unit->debug_frames[function];
    if (*slot)
        free((*slot)->scopes);
    free(*slot);
    f = static_cast<codegen_debug_frame *>(
        malloc(sizeof *f + e->debug_local_count * sizeof *f->locals));
    if (!f)
        common::out_of_memory();
    f->frame_register = static_cast<uint8_t>(frame_register);
    f->count = 0;
    f->scope_count = 0;
    f->scopes = nullptr; /* (codegen_debug_scopes_store, after the printing) */
    for (const auto &debug_local :
         common::vspan(e->debug_locals, e->debug_local_count)) {
        codegen_debug_local l = debug_local;

        if (!l.is_placed)
            continue;
        l.base_register = 0;
        /* (a parameter left above a realigned frame: from the register the
           caller's stack is reached by, unmoved) */
        if (incoming_register && l.offset >= 0)
            l.base_register = static_cast<uint8_t>(incoming_register);
        else
            l.offset += delta;
        f->locals[f->count++] = l;
    }
    *slot = f;
}

VPRIV void codegen_debug_function_begin(codegen_context *e)
{
    e->debug_local_count = 0;
    e->debug_scope_count = e->debug_scope_current = 0;
    e->debug_position_count = 0;
}

VPRIV uint32_t codegen_debug_statement_enter(codegen_context *e, uint32_t n,
                                             uint32_t function)
{
    cc::Context *c = e->compile_context;
    uint32_t outer = e->debug_scope_current;

    if (!e->unit->debug_frames || !n)
        return outer;
    if (c->nodes[n].op == cc::AST_NODE_BLOCK) {
        if (n == c->syms[function].body)
            return outer;
        if (e->debug_scope_count + 2 > e->debug_scope_capacity) {
            e->debug_scope_capacity = 2 * e->debug_scope_capacity + 32;
            e->debug_scopes = static_cast<codegen_debug_scope *>(
                realloc(e->debug_scopes,
                        e->debug_scope_capacity * sizeof *e->debug_scopes));
            if (!e->debug_scopes)
                common::out_of_memory();
        }
        codegen_debug_scope *s = &e->debug_scopes[++e->debug_scope_count];

        *s = VCC_LITERAL(codegen_debug_scope, outer, 0, 0, false, false);
        e->debug_scope_current = e->debug_scope_count;
        return outer;
    }
    if (!outer)
        return outer;
    if (e->debug_position_count == e->debug_position_capacity) {
        e->debug_position_capacity = 2 * e->debug_position_capacity + 64;
        e->debug_positions = static_cast<codegen_debug_position *>(
            realloc(e->debug_positions,
                    e->debug_position_capacity * sizeof *e->debug_positions));
        if (!e->debug_positions)
            common::out_of_memory();
    }
    e->debug_positions[e->debug_position_count++] =
        VCC_LITERAL(codegen_debug_position, outer, c->nodes[n].loc);
    return outer;
}

VPRIV void codegen_debug_statement_leave(codegen_context *e, uint32_t scope)
{
    e->debug_scope_current = scope;
}

VPRIV void codegen_debug_row_append(codegen_context *e, common::tbuf *b,
                                    uint32_t function, uint32_t row)
{
    const struct codegen_debug_row *r = &e->debug_rows[row];
    const char *end = "";

    if (!row)
        end = " prologue_end";
    common::vtext_format_append(b, "\t.loc\t%u %u %u%s\n", r->file, r->line,
                                r->column, end);
    if (e->unit->debug_frames && e->debug_scope_count)
        common::vtext_format_append(b, ".Ldbg_r%u_%u:\n", function, row);
}

/* a noted position as the line rows have it */
struct debug_place {
    uint32_t file, line, column, scope;
};

static int debug_place_compare(const void *a, const void *b)
{
    const auto *x = static_cast<const debug_place *>(a);
    const auto *y = static_cast<const debug_place *>(b);

    if (x->file != y->file) {
        if (x->file < y->file) {
            return -1;
        } else {
            return 1;
        }
    }
    if (x->line != y->line) {
        if (x->line < y->line) {
            return -1;
        } else {
            return 1;
        }
    }
    if (x->column != y->column) {
        if (x->column < y->column) {
            return -1;
        } else {
            return 1;
        }
    }
    return 0;
}

/* is row r one the printer writes (the last of several at one record)? */
static bool debug_row_is_printed(const codegen_context *e, uint32_t r)
{
    return r + 1 == e->debug_row_count ||
           e->debug_rows[r + 1].record_index != e->debug_rows[r].record_index;
}

/* a ranged block as the sibling check orders them */
struct debug_span {
    uint32_t parent, first_row, scope;
};

static int debug_span_compare(const void *a, const void *b)
{
    const auto *x = static_cast<const debug_span *>(a);
    const auto *y = static_cast<const debug_span *>(b);

    if (x->parent != y->parent) {
        if (x->parent < y->parent) {
            return -1;
        } else {
            return 1;
        }
    }
    if (x->first_row != y->first_row) {
        if (x->first_row < y->first_row) {
            return -1;
        } else {
            return 1;
        }
    }
    if (x->scope < y->scope) {
        return -1;
    } else {
        return static_cast<int>(x->scope > y->scope);
    }
}

/* a block whose span meets a sibling's (code moved, or one place on two
   blocks' lines) is not told apart: its objects go to the block around */
static bool debug_scopes_separate_once(codegen_debug_scope *scopes, uint32_t n)
{
    auto *spans = static_cast<debug_span *>(
        malloc((static_cast<size_t>(n) + 1) * sizeof(debug_span)));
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
            spans[count++] =
                VCC_LITERAL(debug_span, in, scopes[i].first_row, i);
        }
    qsort(spans, count, sizeof *spans, debug_span_compare);
    /* reaching: the sibling so far whose span ends last */
    for (uint32_t i = 1; i < count; i++) {
        if (spans[i].parent != spans[reaching].parent) {
            reaching = i;
            continue;
        }
        codegen_debug_scope *before = &scopes[spans[reaching].scope];
        codegen_debug_scope *here = &scopes[spans[i].scope];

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
static void debug_scopes_separate(codegen_debug_scope *scopes, uint32_t n)
{
    while (debug_scopes_separate_once(scopes, n))
        ;
}

VPRIV void codegen_debug_scopes_store(codegen_context *e, uint32_t function)
{
    codegen_debug_frame *f;
    codegen_debug_scope *scopes;
    debug_place *places;
    uint32_t count = 0, n = e->debug_scope_count;

    if (!e->unit->debug_frames || !n)
        return;
    f = e->unit->debug_frames[function];
    if (!f)
        return;
    places = static_cast<debug_place *>(malloc(
        (static_cast<size_t>(e->debug_position_count) + 1) * sizeof *places));
    scopes = static_cast<codegen_debug_scope *>(
        malloc((static_cast<size_t>(n) + 1) * sizeof *scopes));
    if (!places || !scopes)
        common::out_of_memory();
    memcpy(scopes + 1, e->debug_scopes + 1,
           static_cast<size_t>(n) * sizeof *scopes);
    scopes[0] = VCC_LITERAL(codegen_debug_scope, 0, 0, 0, false, false);
    for (uint32_t i = 0; i < e->debug_position_count; i++) {
        debug_place *p = &places[count];

        if (codegen_debug_location_get(e, e->debug_positions[i].location,
                                       &p->file, &p->line, &p->column)) {
            p->scope = e->debug_positions[i].scope;
            count++;
        }
    }
    qsort(places, count, sizeof *places, debug_place_compare);
    for (uint32_t r = 0; r < e->debug_row_count; r++) {
        debug_place key = {.file = e->debug_rows[r].file,
                           .line = e->debug_rows[r].line,
                           .column = e->debug_rows[r].column,
                           .scope = 0};
        uint32_t low = 0, high = count, next = r + 1;

        if (!debug_row_is_printed(e, r))
            continue;
        while (next < e->debug_row_count && !debug_row_is_printed(e, next))
            next++;
        if (next == e->debug_row_count)
            next = UINT32_MAX;
        while (low < high) {
            uint32_t middle = low + (high - low) / 2;

            if (debug_place_compare(&places[middle], &key) < 0)
                low = middle + 1;
            else
                high = middle;
        }
        for (; low < count && !debug_place_compare(&places[low], &key); low++)
            for (uint32_t k = places[low].scope; k; k = scopes[k].parent) {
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
