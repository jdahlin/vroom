/*
 * sema.cpp: sema's entry point (sema.h): a translation unit analysed
 * by the rules (rules/) once parsed, then, when well-formed, lowered
 * (lower/).  The
 * only file that names both.
 */
module;

#include <atomic>
#include <time.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

module cplusplus;

import :internal;
import :context;
import :sema;
import :lower;
import :rules_class;
import :rules_basic;
import :rules_expression;
import :rules_template;

extern "C++" {

#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
namespace cplusplus::sema { [[noreturn]] void hack_give_up(const char *); }
namespace common { void hack_table_full() { cplusplus::sema::hack_give_up("a map is full"); } }
namespace cplusplus::sema
{
uint32_t hack_body_time[1 << 22];
int hack_parts, hack_part, hack_forks = 1, hack_lowerers = 1;
bool hack_forked;
constinit thread_local int hack_me;
constinit thread_local bool hack_refused;
bool hack_threaded;
int hack_width = 0;
std::atomic<int> hack_type_word;
bool hack_sema;
constinit thread_local int hack_segment;
unsigned char *hack_settled;
void hack_give_up(const char *why)
{
    if (getenv("HACK_SAY"))
        fprintf(stderr, "sema on threads given up: %s\n", why);
    static std::atomic_flag once;
    if (once.test_and_set())
        for (;;)
            pause();
    static char text[1 << 20];
    static char *arguments[1 << 16];
    const int fd = open("/proc/self/cmdline", O_RDONLY);
    const ssize_t n = read(fd, text, sizeof text - 1);
    close(fd);
    int count = 0;
    for (ssize_t i = 0; i < n; i += static_cast<ssize_t>(strlen(text + i)) + 1)
        arguments[count++] = text + i;
    setenv("HACK_SEMA", "0", 1);
    execv("/proc/self/exe", arguments);
    _exit(126);
}
static std::atomic<int> hack_owner;
static int hack_depth;
double hack_waited[hack_most], hack_waited_own[hack_most];
uint64_t hack_holds[40], hack_times[40];
static int hack_site;
static uint64_t hack_since;
/* who has what, and who waits for whom: under hack_graph */
static std::atomic<int> hack_graph;
struct HackGraph {
    HackGraph() { while (hack_graph.exchange(1, std::memory_order_acquire)) while (hack_graph.load(std::memory_order_relaxed)) __builtin_ia32_pause(); }
    ~HackGraph() { hack_graph.store(0, std::memory_order_release); }
};
struct alignas(64) HackHas {
    uint64_t keys[510];
    int count;
    /* 0: none; else the thread's number plus one */
    std::atomic<int> waits_on;
    uint64_t waits_key;
};
static HackHas hack_has[hack_most];
static constinit thread_local int hack_borrowed;
/* whether `from`, through who it waits for, waits for `me` */
static bool hack_leads(int from, int me)
{
    for (int steps = 0; steps < hack_most; steps++) {
        const int next = hack_has[from].waits_on.load(std::memory_order_relaxed) - 1;
        if (next < 0)
            return false;
        if (next == me)
            return true;
        from = next;
    }
    return false;
}
static double hack_clock() { timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return static_cast<double>(t.tv_sec) * 1e3 + static_cast<double>(t.tv_nsec) * 1e-6; }
static int hack_owner_of(uint64_t key)
{
    for (int t = 0; t <= hack_width; t++)
        for (int i = hack_has[t].count; i-- > 0;)
            if (hack_has[t].keys[i] == key)
                return t;
    return -1;
}
/* 1: nobody has it (now this thread's, if `take`), 0: a recursion */
static bool hack_ask(uint64_t key, bool take)
{
    const int me = hack_me;
    HackHas &mine = hack_has[me];
    for (;;) {
        {
            HackGraph graph;
            const int owner = hack_owner_of(key);
            if (owner == me)
                return false;
            if (owner < 0) {
                if (take) {
                    if (mine.count == 510)
                        hack_give_up("too much is made at once");
                    mine.keys[mine.count++] = key;
                }
                return true;
            }
            if (hack_leads(owner, me))
                return false;
            mine.waits_key = key;
            mine.waits_on.store(owner + 1, std::memory_order_relaxed);
        }
        const double from = hack_clock();
        while (mine.waits_on.load(std::memory_order_acquire))
            __builtin_ia32_pause();
        hack_waited_own[me] += hack_clock() - from;
    }
}
bool hack_own(uint64_t key) { return hack_ask(key, true); }
bool hack_wait(uint64_t key) { return hack_ask(key, false); }
void hack_disown_last()
{
    HackHas &mine = hack_has[hack_me];
    HackGraph graph;
    const uint64_t key = mine.keys[--mine.count];
    for (int t = 0; t <= hack_width; t++)
        if (hack_has[t].waits_on.load(std::memory_order_relaxed) == hack_me + 1 && hack_has[t].waits_key == key)
            hack_has[t].waits_on.store(0, std::memory_order_release);
}
void hack_lock(int site)
{
    const int me = hack_me + 1;
    if (hack_owner.load(std::memory_order_relaxed) == me) {
        hack_depth++;
        return;
    }
    if (hack_borrowed) {
        hack_borrowed++;
        return;
    }
    int none = 0;
    if (!hack_owner.compare_exchange_strong(none, me, std::memory_order_acquire)) {
        const double from = hack_clock();
        uint32_t spins = 0;
        do {
            while (const int holder = hack_owner.load(std::memory_order_relaxed)) {
                __builtin_ia32_pause();
                /* (one that waits for this thread lends it) */
                if (++spins % 64 == 0 && hack_sema && hack_has[holder - 1].waits_on.load(std::memory_order_relaxed)) {
                    HackGraph graph;
                    if (hack_owner.load(std::memory_order_relaxed) == holder && hack_leads(holder - 1, hack_me)) {
                        hack_borrowed = 1;
                        return;
                    }
                }
            }
            none = 0;
        } while (!hack_owner.compare_exchange_weak(none, me, std::memory_order_acquire));
        hack_waited[hack_me] += hack_clock() - from;
    }
    hack_depth = 1;
    hack_site = site;
    hack_since = __builtin_ia32_rdtsc();
}
void hack_unlock()
{
    if (hack_borrowed) {
        hack_borrowed--;
        return;
    }
    if (hack_depth == 1) {
        hack_holds[hack_site] += __builtin_ia32_rdtsc() - hack_since;
        hack_times[hack_site]++;
    }
    if (!--hack_depth)
        hack_owner.store(0, std::memory_order_release);
}
void hack_number_closures(Context &context)
{
    /* (the closure types' numbers first, the same in each) */
    for (uint32_t i = 1; (i = context.hack_skip(i)) < context.next_declaration().hashed(); i++)
        if (auto c = context.declaration(DeclarationIndex::numbered(i)).as_class())
            if (auto closure = c->closure(); closure && !Context::closure_numbered(*closure))
                (void)context.unit_number(closure->type());
}
static unsigned char hack_marks[1 << 24];
void hack_disown(uint32_t end) { for (uint32_t i = 0; i < end; i++) if (hack_marks[i] == 1) hack_marks[i] = 2; }
bool hack_split(uint32_t d) { return hack_parts && hack_marks[d]; }
bool hack_foreign(uint32_t d) { return hack_parts && hack_marks[d] == 2; }
void hack_mark(uint32_t d, bool foreign) { hack_marks[d] = foreign ? 2 : 1; }


struct Analysis::State {
    State(const Parser &parser, DiagnosticSink &sink, Options options)
        : parser(parser), options(options), context(parser.tokens, sink),
          names(context)
    {
        context.shown = names;
    }
    const Parser &parser;
    Options options;
    Context context;
    DefaultsLeftOut names;
    /* the translation unit's first declarations, analysed before the rest
       was parsed (leading_declarations) */
    uint32_t leading = 0;
    /* a definition made with them (leading_declarations) was ill-formed */
    bool early_errors = false;
    bool early_ones_stale = false;
    /* a #pragma weak or redefine_extname whose entity they do not declare: a
       unit that does not include the pragma may declare that */
    bool names_waiting = false;
    /* what one of them asked for that had no definition: one that the
       translation unit defines may give another answer */
    OwnedArray<DeclarationIndex> undefined_early;
    /* what the context has the rules do.  (Members, not static functions:
       GCC 14 fails internally on those, where a module's inline functions
       are.) */
    static Checked define_function(Context &context, Function function);
    static bool is_trivially_copyable(Context &context, Class c);
    static Checked define_initializer(Context &context, Variable variable);
};

/* Context::define_function */
Checked Analysis::State::define_function(Context &context, Function function)
{
    return TemplateRules(context).define(function);
}

/* Context::is_trivially_copyable */
bool Analysis::State::is_trivially_copyable(Context &context, Class c)
{
    return SpecialMemberRules(context).is_trivially_copyable(c);
}

/* Context::define_initializer */
Checked Analysis::State::define_initializer(Context &context, Variable variable)
{
    return TemplateRules(context).define(variable);
}

Analysis::Analysis(const Parser &parser, DiagnosticSink &sink, Options options)
    : state(parser, sink, options)
{
    Context &context = (*state).context;
    context.define_function = State::define_function;
    context.define_initializer = State::define_initializer;
    context.is_trivially_copyable = State::is_trivially_copyable;
}

Analysis::~Analysis() = default;

/* [abi:non-trivial-parameters]: the lowering asks how each class is passed.
   One that was not complete where a call, definition or trait asked
   declares its copy members now, once for every path to the lowering */
static void settle_class_passing(Context &context)
{
    SpecialMemberRules special(context);
    /* (declaring one's may name another: the list grows) */
    size_t next = 0;
    while (next < context.unsettled_passing.size()) {
        Class c = context.unsettled_passing[next++];
        if (c.is_defined() && !Declaration(c).is_pattern())
            special.prepare_calls(Type::of_class(c));
    }
}

void Analysis::leading_declarations(const OwnedArray<NodeIndex> &parsed)
{
    leading_step(parsed, false);
}

void Analysis::units_ahead(const OwnedArray<NodeIndex> &parsed)
{
    leading_step(parsed, true);
}

void Analysis::leading_step(const OwnedArray<NodeIndex> &parsed, bool units)
{
    State &s = *state;
    Context &context = s.context;
    context.severities_from(s.parser.diagnostics);
    context.after_syntax_errors = s.parser.diagnostics.error_count != 0;
    /* (the parser goes on after this step: the views are this step's) */
    const SyntaxContext syntax(s.parser.tree, s.parser.tokens, s.parser);
    SyntaxScope views(syntax);
    context.leading = true;
    bool found = true;
    if (units) {
        found = analyse_units_ahead(context, parsed);
    } else {
        analyse_leading_declarations(context, parsed);
        s.leading = parsed.size();
    }
    context.leading = false;
    /* [temp.point]/7: the end of the translation unit is a point of
       instantiation of each specialization used so far; so is where it was
       used, and here, after that, they are defined once for whatever the
       translation unit goes on with.  "If two different points of
       instantiation give a template specialization different meanings
       according to the one-definition rule" the program is ill-formed, no
       diagnostic required; compilers take the end's, so leading_missed
       tells when this one may differ */
    const uint32_t errors = context.errors();
    context.early_definitions = true;
    OwnedArray<DeclarationIndex> undefined;
    context.collect_undefined(undefined);
    TemplateRules(context).define_used(false);
    context.collect_undefined(none_value);
    context.early_definitions = false;
    for (DeclarationIndex asked : undefined)
        if (!context.declaration(asked).is_defined())
            s.undefined_early.append(asked);
    context.early_end = context.next_declaration();
    s.early_errors = !found || context.errors() != errors;
    s.names_waiting =
        context.watch() &&
        (!context.symbol_pragmas_waiting.empty() ||
         context.symbol_pragmas_read < context.symbol_pragma_count());
}

void Analysis::watched_by(PrefixWatch &watch)
{
    (*state).context.watched_by(watch);
}

void Analysis::unit_begins(uint32_t token)
{
    Context &context = (*state).context;
    context.leading_early = static_cast<uint32_t>(context.named_early.end() -
                                                  context.named_early.begin());
    context.leading_used = context.used_instantiations.size();
    context.leading_used_variables = context.used_variables.size();
    (*context.watch())
        .unit_begins(context.watched_text, context.next_declaration().hashed(),
                     token);
}

bool Analysis::leading_missed() const
{
    const State &s = *state;
    return s.early_errors || s.early_ones_stale || s.names_waiting;
}

void Analysis::translation_unit(Optional<SyntaxRelease &> release)
{
    State &s = *state;
    Context &context = s.context;
    context.syntax_release = release;
    context.severities_from(s.parser.diagnostics);
    context.after_syntax_errors = s.parser.diagnostics.error_count != 0;
    /* the views read the tree as it is now: its arrays must not move while
       this step runs */
    const SyntaxContext syntax(s.parser.tree, s.parser.tokens, s.parser);
    SyntaxScope views(syntax);
    Measurement analysis(s.options.statistics);
    if (const char *hack = getenv("HACK_PART"))
        sscanf(hack, "%d/%d/%d/%d", &context.part, &context.parts, &context.chunk, &hack_forks);
    if (const char *hack = getenv("HACK_LOWER")) {
        hack_lowerers = atoi(hack);
        if (strchr(hack, 'e')) /* (Ne: before the instantiations the end of the unit makes) */
            hack_forks = hack_lowerers;
        context.part = 0, context.parts = 1, context.chunk = 16;
    }
    hack_parts = context.parts, hack_part = context.part;
    context.translation_unit = SyntaxRef(s.parser.tree.root);
    analyse_translation_unit(
        context, syntax::TranslationUnit(context.translation_unit), s.leading);
    end_of_translation_unit(context);
    s.early_ones_stale = ArgumentDependentLookup::early_ones_stale(context);
    context.hidings_settled();
    for (DeclarationIndex asked : s.undefined_early)
        s.early_ones_stale =
            s.early_ones_stale || context.declaration(asked).is_defined();
    for (TokenIndex unread : s.parser.unread_attributes)
        context.ill_formed(SyntaxElement::from_token(unread),
                           "ext:gnu_attributes",
                           "'clang::unsafe_buffer_usage' attribute takes no "
                           "arguments");
    LambdaEscapes(context).unit();
    analysis.stop();
    if (s.options.statistics)
        context.print_statistics(s.options.errfd, analysis);
}

void Analysis::lower(cc::Unit &unit, const char *main_path)
{
    State &s = *state;
    Context &context = s.context;
    const SyntaxContext syntax(s.parser.tree, s.parser.tokens, s.parser);
    SyntaxScope views(syntax);
    context.lowering_begins();
    settle_class_passing(context);
    BackEnd back_end(unit);
    Lowering lowering(context, back_end);
    lowering.translation_unit(main_path);
    if (s.options.statistics)
        dprintf(s.options.errfd, "analysis-statistics: constant-visits\t%llu\n",
                static_cast<unsigned long long>(lowering.constant_visits()));
}

uint32_t Analysis::errors() const
{
    return (*state).context.errors();
}

uint32_t Analysis::refusals() const
{
    return (*state).context.refusals();
}

void Analysis::write_claims(Claims wanted, common::Buffer *out)
{
    Context &context = (*state).context;
    if (wanted.declarations) {
        common::buffer_string_append(out, "#cxx-dump declaration-claims\n");
        context.write_declaration_claims(out);
    }
    if (wanted.lookups) {
        common::buffer_string_append(out, "#cxx-dump lookup-claims\n");
        context.write_lookup_claims(out);
        common::buffer_string_append(out, "#cxx-dump declared-places\n");
        context.write_declared_places(out);
    }
    if (wanted.layouts) {
        common::buffer_string_append(out, "#cxx-dump layout-claims\n");
        context.write_layout_claims(out);
    }
}

} // namespace cplusplus::sema

} // extern "C++"
