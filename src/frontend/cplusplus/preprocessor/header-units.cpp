/*
 * header-units.cpp: a header's preprocessing recorded once and replayed in
 * later translation units of the process (doc/PLAN-header-units.md HU1,
 * -fcxx-header-units; what a unit is: header-units.h).
 *
 * The cache is process-wide (vbuild's in-process compiles and vpp --batch
 * run translation units on several threads): a unit is private to the
 * translation unit recording it until it is published, and never written
 * after; the registry is behind one mutex.
 */
#include "header-units.h"

#include "frontend/cplusplus/compile.h"
#include "../parse/parsed-units.h"

#include <pthread.h>
#include <stdio.h>
#include <sys/stat.h>

namespace cplusplus
{

/* counters for bench/build/header-units.py (cplusplus_header_unit_stats) */
/* per thread (a counter shared by all threads would move its cache line
   between cores at every #include): summed when asked */
struct unit_counters {
    unsigned long long skipped[6], chunk_counts[4], chunk_tokens[4];
    unsigned long long recorded, published, replayed, tokens_replayed,
        rejected[8];
    unit_counters *next;
};
static unit_counters *unit_counter_list;
static pthread_mutex_t unit_counter_lock = PTHREAD_MUTEX_INITIALIZER;
static thread_local unit_counters *unit_counters_here;

static unit_counters &counters()
{
    if (!unit_counters_here) {
        static unit_counters storage[1024];
        static size_t used;
        pthread_mutex_lock(&unit_counter_lock);
        unit_counters *c = &storage[used % 1024];
        if (used < 1024) {
            used++;
            c->next = unit_counter_list;
            unit_counter_list = c;
        }
        pthread_mutex_unlock(&unit_counter_lock);
        unit_counters_here = c;
    }
    return *unit_counters_here;
}

namespace
{

uint64_t fnv(const void *data, size_t length,
             uint64_t h = 1469598103934665603ull)
{
    const unsigned char *p = static_cast<const unsigned char *>(data);
    for (size_t i = 0; i < length; i++) {
        h ^= p[i];
        h *= 1099511628211ull;
    }
    return h;
}

/* the registry: units by (device, inode), each bucket a list */
constexpr size_t registry_buckets = 4096;

struct unit_registry {
    pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
    owned_objects<header_unit> units;
    owned_objects<unit_tree_node> nodes;
    owned_objects<unit_tree_edge> edges;
    owned_objects<unit_leaf> leaves;
    owned_objects<unit_tree_root> roots;
    owned_objects<parsed_chunk> chunks;
    /* list heads, read without the lock (header-units.h) */
    unit_tree_root *buckets[registry_buckets] = {};
};

/* made once, never destroyed (units outlive every translation unit) */
alignas(unit_registry) unsigned char registry_storage[sizeof(unit_registry)];
pthread_once_t registry_once = PTHREAD_ONCE_INIT;
unit_registry *registry_pointer;

void registry_make()
{
    registry_pointer = new (owned_placement{}, registry_storage) unit_registry;
}

unit_registry &registry_get()
{
    pthread_once(&registry_once, registry_make);
    return *registry_pointer;
}

size_t bucket_of(uint64_t device, uint64_t inode)
{
    return static_cast<size_t>((device * 31 + inode) % registry_buckets);
}

void unit_string_set(header_unit &u, unit_string &s, const char *text,
                     size_t length)
{
    s.offset = static_cast<uint32_t>(u.strings.size());
    s.length = static_cast<uint32_t>(length);
    vbuffer_append(u.strings.get(), text, length);
}

const char *unit_string_text(const header_unit &u, const unit_string &s)
{
    return u.strings.data() + s.offset;
}

void unit_clear(header_unit &u)
{
    u.strings.clear();
    u.identifiers.resize(0);
    u.files.resize(0);
    u.tokens.resize(0);
    u.events.resize(0);
    u.macros.resize(0);
    u.elements.resize(0);
    u.parameters.resize(0);
    u.includes.resize(0);
    u.scratches.resize(0);
    u.pragmas.resize(0);
    u.inputs.resize(0);
    u.not_macros.resize(0);
    u.local_identifier.resize(0);
    u.local_file.resize(0);
    u.not_macro_seen.resize(0);
    u.converted.resize(0);
    u.converted_ok.resize(0);
    u.converted_values.resize(0);
}

/* the unit's number of a translation unit's identifier, made at the
   recording's present point if new */
uint32_t local_identifier(preprocessor &p, header_unit &u, uint32_t id)
{
    if (u.local_identifier.size() <= id) {
        size_t old = u.local_identifier.size();
        u.local_identifier.resize(id + 1);
        memset(u.local_identifier.data() + old, 0,
               (id + 1 - old) * sizeof(uint32_t));
    }
    if (!u.local_identifier[id]) {
        unit_identifier e;
        size_t n;
        const char *s = p.identifier_spelling(id, &n);
        unit_string_set(u, e.spelling, s, n);
        e.first_token = static_cast<uint32_t>(u.tokens.size());
        e.first_event = static_cast<uint32_t>(u.events.size());
        u.identifiers.append(e);
        u.not_macro_seen.append(0);
        u.local_identifier[id] = static_cast<uint32_t>(u.identifiers.size());
    }
    return u.local_identifier[id] - 1;
}

} // namespace

uint64_t preprocessor::macro_hash(int32_t index)
{
    size_t i = static_cast<size_t>(index);
    if (macro_hashes.size() <= i) {
        size_t old = macro_hashes.size();
        macro_hashes.resize(i + 1);
        memset(macro_hashes.data() + old, 0, (i + 1 - old) * sizeof(uint64_t));
    }
    if (!macro_hashes[i]) {
        owned_buffer text;
        write_definition(index, text.get());
        uint64_t h = fnv(text.data(), text.size());
        if (!h)
            h = 1;
        macro_hashes[i] = h;
    }
    return macro_hashes[i];
}

/* a defined input's value: the definition and where it is (a replayed
   token from it is spelled there: two files may define a macro alike) */
static uint64_t defined_input_value(preprocessor &p, source_files &files,
                                    int32_t index)
{
    uint64_t h = p.macro_hash(index);
    const macro_definition &m = p.macros[static_cast<size_t>(index)];
    const source_files::entry *e = files.find(m.location);
    if (!e)
        return h;
    if (e->identified) {
        h = fnv(&e->device, sizeof e->device, h);
        h = fnv(&e->inode, sizeof e->inode, h);
    } else
        h = fnv(e->name.c_str(), strlen(e->name.c_str()), h);
    uint32_t offset = m.location - e->base;
    return fnv(&offset, sizeof offset, h);
}

/* where a location of the translation unit is in the unit being recorded:
   its file's number, the offset in *offset; false (and the recording not a
   unit) for a scratch file */
static bool unit_location(preprocessor &p, source_files &files,
                          const source_files::entry *own, header_unit &u,
                          source_location location, uint16_t *file,
                          uint32_t *offset)
{
    const source_files::entry *e = files.find(location);
    if (!e)
        return false;
    size_t index = e->index;
    /* a scratch file the unit made (unit_record_scratch) is one of its
       files; another one is not */
    if (e->scratch && (u.local_file.size() <= index || !u.local_file[index]))
        return false;
    if (u.local_file.size() <= index) {
        size_t old = u.local_file.size();
        u.local_file.resize(index + 1);
        memset(u.local_file.data() + old, 0,
               (index + 1 - old) * sizeof(uint16_t));
    }
    if (!u.local_file[index]) {
        if (u.files.size() + 1 >= unit_no_file)
            return false;
        unit_file f;
        unit_string_set(u, f.name, e->name.c_str(), strlen(e->name.c_str()));
        f.own = e == own;
        f.identified = e->identified;
        f.device = e->device;
        f.inode = e->inode;
        f.size = e->file.size;
        if (!f.identified) {
            source_files::entry &w = files[index];
            if (!w.text_hash)
                w.text_hash = fnv(w.file.physical_characters, w.file.size) | 1;
            f.hash = w.text_hash;
        }
        u.files.append(f);
        u.local_file[index] = static_cast<uint16_t>(u.files.size());
    }
    (void)p;
    *file = static_cast<uint16_t>(u.local_file[index] - 1);
    *offset = location - e->base;
    return true;
}

static bool unit_token_of(preprocessor &p, source_files &files,
                          const source_files::entry *own, header_unit &u,
                          const preprocessing_token &t, unit_token *out)
{
    out->token = t;
    uint32_t offset;
    if (!unit_location(p, files, own, u, t.location, &out->file, &offset))
        return false;
    out->token.location = offset;
    out->expansion_file = unit_no_file;
    if (t.expansion) {
        if (!unit_location(p, files, own, u, t.expansion, &out->expansion_file,
                           &offset))
            return false;
        out->token.expansion = offset;
    }
    if (t.kind == preprocessing_token_kind::identifier && t.identifier)
        out->token.identifier = local_identifier(p, u, t.identifier - 1) + 1;
    return true;
}

/* one test of a unit's path through its tree, and its value */
struct unit_test {
    unit_test_kind kind;
    const char *name;
    size_t length;
    uint32_t param;
    uint64_t value;
};

/* a unit's tests in the order its inputs were read: the search path
   first, then each input, then the names that must not be macros */
static void unit_tests_of(const header_unit &u, owned_array<unit_test> &out)
{
    out.append({unit_test_kind::search, "", 0, u.search_depth, u.search_hash});
    for (const unit_input &input : u.inputs) {
        const unit_identifier &n = u.identifiers[input.name];
        unit_test t{unit_test_kind::macro, unit_string_text(u, n.spelling),
                    n.spelling.length, 0, 0};
        switch (input.kind) {
        case unit_input_kind::undefined:
            break;
        case unit_input_kind::defined:
            t.value = input.value | 1;
            break;
        case unit_input_kind::file:
            t.kind = unit_test_kind::file;
            t.value = input.value;
            break;
        case unit_input_kind::level:
            t.kind = unit_test_kind::level;
            t.value = input.value;
            break;
        }
        out.append(t);
    }
    for (uint32_t local : u.not_macros) {
        const unit_identifier &n = u.identifiers[local];
        out.append({unit_test_kind::not_macro, unit_string_text(u, n.spelling),
                    n.spelling.length, 0, 0});
    }
}

/* a node's test is this one (its kind, name and parameter) */
static bool unit_node_tests(const unit_tree_node &node, const unit_test &t)
{
    return node.kind == t.kind && node.param == t.param &&
           node.name.size() == t.length &&
           !memcmp(node.name.data(), t.name, t.length);
}

/* the value a node's test has in this translation unit, the file just
   entered */
static uint64_t unit_test_value(preprocessor &p, const unit_tree_node &node,
                                const char *entered_name)
{
    if (node.kind == unit_test_kind::search)
        return p.search_prefix_hash(node.param);
    uint32_t id = p.find_identifier(node.name.data(), node.name.size());
    int32_t m = -1;
    if (id != UINT32_MAX)
        m = p.identifiers[id].macro;
    switch (node.kind) {
    case unit_test_kind::macro:
        if (m < 0)
            return 0;
        return defined_input_value(p, p.files, m) | 1;
    case unit_test_kind::file:
        if (m < 0)
            return 0;
        return fnv(entered_name, strlen(entered_name));
    case unit_test_kind::level:
        if (m < 0)
            return 0;
        return p.inclusions.size() - 1;
    case unit_test_kind::not_macro:
        if (m < 0)
            return 0;
        return 1;
    case unit_test_kind::search:
        break;
    }
    return 0;
}

/* the tree of a header file and options key (under the lock), made if
   asked */
/* acquire and release on the lists' heads (header-units.h) */
template <typename T> static T *list_head(T *const *head)
{
    return __atomic_load_n(head, __ATOMIC_ACQUIRE);
}

template <typename T> static void list_publish(T **head, T *entry)
{
    __atomic_store_n(head, entry, __ATOMIC_RELEASE);
}

/* the tree of a header file and options key, or none; made if asked (then
   under the lock) */
static unit_tree_node *unit_tree_root_of(unit_registry &reg, uint64_t device,
                                         uint64_t inode, uint64_t size,
                                         uint64_t mtime, uint64_t options,
                                         bool make)
{
    unit_tree_root **bucket = &reg.buckets[bucket_of(device, inode)];
    for (unit_tree_root *r = list_head(bucket); r; r = r->next)
        if (r->device == device && r->inode == inode && r->size == size &&
            r->mtime == mtime && r->options == options)
            return r->node;
    if (!make)
        return nullptr;
    unit_tree_root &r = reg.roots.make();
    r = {device, inode, size, mtime, options, &reg.nodes.make(), *bucket};
    list_publish(bucket, &r);
    return r.node;
}

static void leaf_add(unit_registry &reg, unit_leaf **head, header_unit *u)
{
    unit_leaf &l = reg.leaves.make();
    l = {u, *head};
    list_publish(head, &l);
}

/* a published unit put on its tree's path (under the registry's lock) */
static void unit_tree_insert(unit_registry &reg, unit_tree_node *root,
                             header_unit *u)
{
    owned_array<unit_test> tests;
    unit_tests_of(*u, tests);
    unit_tree_node *node = root;
    for (const unit_test &t : tests) {
        if (!__atomic_load_n(&node->has_test, __ATOMIC_ACQUIRE)) {
            node->kind = t.kind;
            node->param = t.param;
            vbuffer_append(node->name.get(), t.name, t.length);
            __atomic_store_n(&node->has_test, 1, __ATOMIC_RELEASE);
        } else if (!unit_node_tests(*node, t)) {
            /* the same values so far but another input next: the unit
               waits here and is tested in full */
            leaf_add(reg, &node->partial, u);
            return;
        }
        unit_tree_node *next = nullptr;
        for (unit_tree_edge *e = list_head(&node->edges); e; e = e->next)
            if (e->value == t.value)
                next = e->child;
        if (!next) {
            next = &reg.nodes.make();
            unit_tree_edge &e = reg.edges.make();
            e = {t.value, next, node->edges};
            list_publish(&node->edges, &e);
        }
        node = next;
    }
    leaf_add(reg, &node->leaves, u);
}

/* ---- parsed chunks (parse/parsed-units.h) ---------------------------- */

void unit_chunk_count(unsigned what, uint64_t tokens)
{
    counters().chunk_counts[what & 3]++;
    counters().chunk_tokens[what & 3] += tokens;
}

parsed_chunk &unit_chunk_make()
{
    unit_registry &reg = registry_get();
    pthread_mutex_lock(&reg.lock);
    parsed_chunk &c = reg.chunks.make();
    pthread_mutex_unlock(&reg.lock);
    return c;
}

void unit_chunk_add(header_unit *unit, parsed_chunk *chunk)
{
    unit_registry &reg = registry_get();
    pthread_mutex_lock(&reg.lock);
    parsed_chunk **head = &unit->chunk_lists[chunk->start_offset % 64];
    chunk->next = *head;
    list_publish(head, chunk);
    pthread_mutex_unlock(&reg.lock);
}

/* (without the lock: the lists only grow at their heads) */
void unit_chunks_at(header_unit *unit, uint32_t offset,
                    owned_array<parsed_chunk *> &out)
{
    for (parsed_chunk *c = list_head(&unit->chunk_lists[offset % 64]); c;
         c = c->next)
        if (c->start_offset == offset)
            out.append(c);
}

/* ---- recording ---------------------------------------------------------- */

void preprocessor::unit_invalidate()
{
    unit_invalidate_because(3);
}

/* why: 0 a scratch token, 3 a directive or pragma, 4 a dynamic macro */
void preprocessor::unit_invalidate_because(unsigned why)
{
    if (!unit_frames.empty() &&
        unit_frames.back().depth == inclusions.size() - 1 &&
        unit_frames.back().valid) {
        unit_frames.back().valid = false;
        unit_frames.back().why = why;
    }
}

} // namespace cplusplus

extern "C" void cplusplus_header_unit_stats(char *out, size_t size)
{
    using namespace cplusplus;
    unit_counters t{};
    pthread_mutex_lock(&unit_counter_lock);
    for (unit_counters *c = unit_counter_list; c; c = c->next) {
        for (int i = 0; i < 6; i++)
            t.skipped[i] += c->skipped[i];
        for (int i = 0; i < 4; i++) {
            t.chunk_counts[i] += c->chunk_counts[i];
            t.chunk_tokens[i] += c->chunk_tokens[i];
        }
        for (int i = 0; i < 8; i++)
            t.rejected[i] += c->rejected[i];
        t.recorded += c->recorded;
        t.published += c->published;
        t.replayed += c->replayed;
        t.tokens_replayed += c->tokens_replayed;
    }
    pthread_mutex_unlock(&unit_counter_lock);
    snprintf(
        out, size,
        "header units: %llu recorded, %llu published, %llu replayed "
        "(%llu tokens); not units: %llu scratch token, %llu diagnostic, "
        "%llu macro read past the end, %llu directive or pragma, "
        "%llu dynamic macro; not tried: %llu mode, %llu #pragma diagnostic "
        "in effect, %llu after an empty macro, %llu macro contexts open, "
        "%llu while a macro is replaced; parsed chunks: %llu recorded "
        "(%llu tokens), %llu replayed (%llu tokens), %llu names answered "
        "otherwise",
        t.recorded, t.published, t.replayed, t.tokens_replayed, t.rejected[0],
        t.rejected[1], t.rejected[2], t.rejected[3], t.rejected[4],
        t.skipped[0], t.skipped[1], t.skipped[2], t.skipped[3], t.skipped[4],
        t.chunk_counts[0], t.chunk_tokens[0], t.chunk_counts[1],
        t.chunk_tokens[1], t.chunk_counts[2]);
}

namespace cplusplus
{

void preprocessor::unit_note_identifier(uint32_t id)
{
    unit_frame &f = unit_frames.back();
    if (f.depth != inclusions.size() - 1)
        return;
    local_identifier(*this, *f.unit, id);
}

void preprocessor::unit_record_not_macro(uint32_t id)
{
    unit_frame &f = unit_frames.back();
    if (f.depth != inclusions.size() - 1)
        return;
    header_unit &u = *f.unit;
    uint32_t local = local_identifier(*this, u, id);
    if (!u.not_macro_seen[local]) {
        u.not_macro_seen[local] = 1;
        u.not_macros.append(local);
    }
}

/* a token read in next(), its flags as read: after the start or a nested
   #include, whether it drops a pending flag; a pending flag from outside
   the unit applied to it makes the inclusion not a unit */
void preprocessor::unit_note_read(const preprocessing_token &t)
{
    unit_frame &f = unit_frames.back();
    if (f.depth != inclusions.size() - 1 || !f.boundary)
        return;
    bool neutral = read_from_file && t.at_start_of_line;
    if (pending_flags && !neutral && f.valid) {
        f.valid = false;
        f.why = 2;
    }
    header_unit &u = *f.unit;
    if (f.boundary == 1)
        u.entry_neutral = neutral;
    else if (!u.includes.empty())
        u.includes[u.includes.size() - 1].next_neutral = neutral;
    f.boundary = 0;
}

void preprocessor::unit_note_search(uint32_t depth)
{
    unit_frame &f = unit_frames.back();
    if (f.depth != inclusions.size() - 1)
        return;
    if (depth > f.unit->search_depth)
        f.unit->search_depth = depth;
}

uint64_t preprocessor::search_prefix_hash(uint32_t n)
{
    if (search_prefix_hashes.empty()) {
        /* in find_header's order: by rank, then as given */
        uint64_t h = 1469598103934665603ull;
        search_prefix_hashes.append(h);
        const auto &dirs = options.include_directories;
        for (unsigned rank = 0; rank < 4; rank++)
            for (size_t i = 0; i < dirs.size(); i++) {
                /* (include-directive.cpp's search_rank) */
                if (static_cast<unsigned>(dirs[i].search) != rank)
                    continue;
                h = fnv(dirs[i].path, strlen(dirs[i].path), h);
                h = fnv(&dirs[i].search, sizeof dirs[i].search, h);
                search_prefix_hashes.append(h);
            }
    }
    if (n >= search_prefix_hashes.size())
        n = static_cast<uint32_t>(search_prefix_hashes.size() - 1);
    return search_prefix_hashes[n];
}

void preprocessor::unit_record_pending()
{
    unit_frame &f = unit_frames.back();
    if (f.depth != inclusions.size() - 1 || !f.valid)
        return;
    uint32_t bits = 0;
    if (pending_start_of_line)
        bits |= 1;
    if (pending_white_space)
        bits |= 2;
    f.unit->events.append({static_cast<uint32_t>(f.unit->tokens.size()),
                           unit_event_kind::pending, bits});
}

void preprocessor::unit_record_token(const preprocessing_token &t)
{
    unit_frame &f = unit_frames.back();
    if (f.depth != inclusions.size() - 1 || !f.valid)
        return;
    unit_token ut;
    ut.from_file = read_from_file;
    if (!unit_token_of(*this, files, inclusions[f.depth].file, *f.unit, t,
                       &ut)) {
        f.valid = false;
        f.why = 0;
        return;
    }
    f.unit->tokens.append(ut);
    token_unit = f.unit;
    token_unit_index = static_cast<uint32_t>(f.unit->tokens.size() - 1);
}

void preprocessor::unit_record_define(int32_t index)
{
    if (unit_frames.empty())
        return;
    unit_frame &f = unit_frames.back();
    if (f.depth != inclusions.size() - 1 || !f.valid)
        return;
    header_unit &u = *f.unit;
    const source_files::entry *own = inclusions[f.depth].file;
    const macro_definition &m = macros[static_cast<size_t>(index)];
    unit_macro um;
    um.definition = m;
    um.definition.name = local_identifier(*this, u, m.name);
    uint32_t offset;
    if (!unit_location(*this, files, own, u, m.location, &um.file, &offset)) {
        f.valid = false;
        return;
    }
    um.definition.location = offset;
    um.definition.first_element = static_cast<uint32_t>(u.elements.size());
    for (uint32_t i = 0; i < m.length; i++) {
        const replacement_element &e = elements[m.first_element + i];
        unit_element ue;
        ue.parameter = e.parameter;
        if (!unit_token_of(*this, files, own, u, e.token, &ue.token)) {
            f.valid = false;
            return;
        }
        u.elements.append(ue);
    }
    um.definition.first_parameter = static_cast<uint32_t>(u.parameters.size());
    for (uint32_t i = 0; i < m.parameter_count; i++)
        u.parameters.append(
            local_identifier(*this, u, parameters[m.first_parameter + i]));
    um.definition.being_replaced = false;
    um.definition.used = false;
    u.macros.append(um);
    u.events.append({static_cast<uint32_t>(u.tokens.size()),
                     unit_event_kind::define,
                     static_cast<uint32_t>(u.macros.size() - 1)});
}

void preprocessor::unit_record_undef(uint32_t id)
{
    if (unit_frames.empty())
        return;
    unit_frame &f = unit_frames.back();
    if (f.depth != inclusions.size() - 1 || !f.valid)
        return;
    header_unit &u = *f.unit;
    uint32_t local = local_identifier(*this, u, id);
    u.events.append({static_cast<uint32_t>(u.tokens.size()),
                     unit_event_kind::undef, local});
}

void preprocessor::unit_record_include(const char *header, size_t length,
                                       bool angled, directive_kind kind,
                                       source_location at)
{
    if (unit_frames.empty())
        return;
    unit_frame &f = unit_frames.back();
    if (f.depth != inclusions.size() - 1 || !f.valid)
        return;
    header_unit &u = *f.unit;
    unit_include ui;
    unit_string_set(u, ui.header, header, length);
    ui.angled = angled;
    ui.kind = kind;
    if (!unit_location(*this, files, inclusions[f.depth].file, u, at,
                       &ui.at_file, &ui.at_offset)) {
        f.valid = false;
        return;
    }
    u.includes.append(ui);
    if (f.boundary == 1)
        u.entry_neutral = true;
    f.boundary = 2;
    u.events.append({static_cast<uint32_t>(u.tokens.size()),
                     unit_event_kind::include,
                     static_cast<uint32_t>(u.includes.size() - 1)});
}

/* the diagnostics that would reach the user: an ignored one (a system
   header's) is the same in every translation unit with these options */
size_t preprocessor::unit_diagnostics_now() const
{
    return diagnostics.messages.size() + diagnostics.error_count +
           diagnostics.warning_count + diagnostics.fatal_count;
}

void preprocessor::unit_record_scratch(const source_files::entry &e)
{
    if (unit_frames.empty())
        return;
    unit_frame &f = unit_frames.back();
    if (f.depth != inclusions.size() - 1 || !f.valid)
        return;
    header_unit &u = *f.unit;
    if (u.files.size() + 1 >= unit_no_file) {
        f.valid = false;
        return;
    }
    unit_scratch sc;
    unit_string_set(u, sc.text,
                    reinterpret_cast<const char *>(e.file.physical_characters),
                    e.file.size);
    unit_file file;
    file.scratch = true;
    file.size = e.file.size;
    u.files.append(file);
    sc.file = static_cast<uint16_t>(u.files.size() - 1);
    if (u.local_file.size() <= e.index) {
        size_t old = u.local_file.size();
        u.local_file.resize(e.index + 1);
        memset(u.local_file.data() + old, 0,
               (e.index + 1 - old) * sizeof(uint16_t));
    }
    u.local_file[e.index] = static_cast<uint16_t>(sc.file + 1);
    u.scratches.append(sc);
    u.events.append({static_cast<uint32_t>(u.tokens.size()),
                     unit_event_kind::scratch,
                     static_cast<uint32_t>(u.scratches.size() - 1)});
}

void preprocessor::unit_record_pragma_tokens(const preprocessing_token *t,
                                             size_t count, source_location at)
{
    if (unit_frames.empty())
        return;
    unit_frame &f = unit_frames.back();
    if (f.depth != inclusions.size() - 1 || !f.valid)
        return;
    header_unit &u = *f.unit;
    const source_files::entry *own = inclusions[f.depth].file;
    unit_pragma up;
    up.first = static_cast<uint32_t>(u.elements.size());
    up.count = static_cast<uint32_t>(count);
    for (size_t i = 0; i < count; i++) {
        unit_element e;
        if (!unit_token_of(*this, files, own, u, t[i], &e.token)) {
            f.valid = false;
            return;
        }
        u.elements.append(e);
    }
    if (!unit_location(*this, files, own, u, at, &up.at_file, &up.at_offset) ||
        !unit_location(*this, files, own, u, pragma_end, &up.end_file,
                       &up.end_offset)) {
        f.valid = false;
        return;
    }
    u.pragmas.append(up);
    u.events.append({static_cast<uint32_t>(u.tokens.size()),
                     unit_event_kind::pragma,
                     static_cast<uint32_t>(u.pragmas.size() - 1)});
}

void preprocessor::unit_record_push_pop(bool push, uint32_t id)
{
    if (unit_frames.empty())
        return;
    unit_frame &f = unit_frames.back();
    if (f.depth != inclusions.size() - 1 || !f.valid)
        return;
    header_unit &u = *f.unit;
    uint32_t local = local_identifier(*this, u, id);
    if (!push) {
        /* a pop of what was pushed before the file: state of the
           translation unit the unit cannot see */
        bool own = false;
        for (size_t i = pushed_macros.size(); i-- > f.pushed_at_entry;)
            if (pushed_macros[i].name == id)
                own = true;
        if (!own) {
            f.valid = false;
            f.why = 3;
            return;
        }
    }
    unit_event_kind k = unit_event_kind::pop_macro;
    if (push)
        k = unit_event_kind::push_macro;
    u.events.append({static_cast<uint32_t>(u.tokens.size()), k, local});
}

void preprocessor::unit_record_pragma(unit_pragma_kind kind)
{
    unit_pragma_ok = true;
    if (unit_frames.empty())
        return;
    unit_frame &f = unit_frames.back();
    if (f.depth != inclusions.size() - 1 || !f.valid)
        return;
    unit_event_kind k = unit_event_kind::once;
    if (kind == unit_pragma_kind::system_header)
        k = unit_event_kind::system_header;
    f.unit->events.append({static_cast<uint32_t>(f.unit->tokens.size()), k, 0});
}

/* the end of a file being recorded: its inputs, guard and end state; the
   unit is published if nothing made it not one */
void preprocessor::unit_end_of_file()
{
    if (unit_frames.empty() ||
        unit_frames.back().depth != inclusions.size() - 1)
        return;
    unit_frame f = unit_frames.back();
    unit_frames.resize(unit_frames.size() - 1);
    header_unit &u = *f.unit;
    const inclusion &in = inclusions.back();
    bool valid = f.valid && unit_diagnostics_now() == f.diagnostics_at_entry &&
                 !replacing && contexts.empty();
    if (valid) {
        owned_array<uint8_t> seen;
        seen.resize(u.identifiers.size() + 1);
        memset(seen.data(), 0, seen.size());
        for (size_t i = in.inputs_begin; i < header_input_reads.size(); i++) {
            const header_input &r = header_input_reads[i];
            uint32_t local = local_identifier(*this, u, r.identifier);
            if (seen.size() <= local) {
                size_t old = seen.size();
                seen.resize(local + 1);
                memset(seen.data() + old, 0, local + 1 - old);
            }
            if (seen[local])
                continue;
            seen[local] = 1;
            unit_input input;
            input.name = local;
            if (r.macro < 0)
                input.kind = unit_input_kind::undefined;
            else {
                dynamic_macro kind =
                    macros[static_cast<size_t>(r.macro)].dynamic;
                if (kind == dynamic_macro::file ||
                    kind == dynamic_macro::file_name) {
                    input.kind = unit_input_kind::file;
                    input.value = fnv(in.file->name.c_str(),
                                      strlen(in.file->name.c_str()));
                } else if (kind == dynamic_macro::include_level) {
                    input.kind = unit_input_kind::level;
                    input.value = inclusions.size() - 1;
                } else {
                    input.kind = unit_input_kind::defined;
                    input.value = defined_input_value(*this, files, r.macro);
                }
            }
            u.inputs.append(input);
        }
        u.search_hash = search_prefix_hash(u.search_depth);
        u.guarded = in.guard_state == 3;
        if (u.guarded)
            u.guard_name = local_identifier(*this, u, in.guard_name);
        u.end_pending = pending_flags;
        u.end_start_of_line = pending_start_of_line;
        u.end_white_space = pending_white_space;
        u.local_identifier.resize(0);
        u.local_file.resize(0);
    }
    unit_registry &reg = registry_get();
    if (valid)
        counters().published++;
    else if (!f.valid)
        counters().rejected[f.why & 7]++;
    else if (unit_diagnostics_now() != f.diagnostics_at_entry)
        counters().rejected[1]++;
    else
        counters().rejected[2]++;
    pthread_mutex_lock(&reg.lock);
    if (valid) {
        u.ready = true;
        unit_tree_insert(reg,
                         unit_tree_root_of(reg, u.device, u.inode, u.size,
                                           u.mtime, u.options, true),
                         &u);
    } else
        unit_clear(u);
    pthread_mutex_unlock(&reg.lock);
}

/* ---- replay ------------------------------------------------------------- */

/* the unit's files that are text, not files (the predefines, the command
   line's -D): present here with the same text, else the unit cannot be
   replayed (they are not in the key) */
static bool unit_texts_present(source_files &files, const header_unit &u)
{
    for (const unit_file &f : u.files) {
        if (f.own || f.identified || f.scratch)
            continue;
        const char *name = u.strings.data() + f.name.offset;
        bool present = false;
        for (size_t i = 0; i < files.size() && !present; i++) {
            source_files::entry &e = files[i];
            if (e.identified || e.scratch || e.file.size != f.size ||
                strlen(e.name.c_str()) != f.name.length ||
                memcmp(e.name.c_str(), name, f.name.length))
                continue;
            if (!e.text_hash)
                e.text_hash = fnv(e.file.physical_characters, e.file.size) | 1;
            present = e.text_hash == f.hash;
        }
        if (!present)
            return false;
    }
    return true;
}

/* whether a published unit's inputs hold here, the file just entered */
static bool unit_inputs_hold(preprocessor &p, const header_unit &u,
                             const char *entered_name)
{
    for (const unit_input &input : u.inputs) {
        const unit_identifier &name = u.identifiers[input.name];
        uint32_t id = p.find_identifier(unit_string_text(u, name.spelling),
                                        name.spelling.length);
        int32_t m = -1;
        if (id != UINT32_MAX)
            m = p.identifiers[id].macro;
        switch (input.kind) {
        case unit_input_kind::undefined:
            if (m >= 0)
                return false;
            break;
        case unit_input_kind::defined:
            if (m < 0 || defined_input_value(p, p.files, m) != input.value)
                return false;
            break;
        case unit_input_kind::file:
            if (m < 0 || fnv(entered_name, strlen(entered_name)) != input.value)
                return false;
            break;
        case unit_input_kind::level:
            if (m < 0 || p.inclusions.size() - 1 != input.value)
                return false;
            break;
        }
    }
    for (uint32_t local : u.not_macros) {
        const unit_identifier &name = u.identifiers[local];
        uint32_t id = p.find_identifier(unit_string_text(u, name.spelling),
                                        name.spelling.length);
        if (id != UINT32_MAX && p.identifiers[id].macro >= 0)
            return false;
    }
    return true;
}

/* an inclusion entered: replayed from a unit whose key and inputs match,
   or recorded */
void preprocessor::unit_begin(inclusion &entered)
{
    if (header_inputs || options.stop_before_main || any_poisoned) {
        counters().skipped[0]++;
        return;
    }
    if (diagnostics.has_mappings()) {
        /* (a #pragma diagnostic in effect: an ignored diagnostic may not be) */
        counters().skipped[1]++;
        return;
    }
    if (!contexts.empty()) {
        counters().skipped[3]++;
        return;
    }
    if (replacing || collecting_arguments) {
        counters().skipped[4]++;
        return;
    }
    struct stat st;
    if (stat_file(entered.file->name.c_str(), &st) != 0)
        return;
    uint64_t mtime = static_cast<uint64_t>(st.st_mtim.tv_sec) * 1000000000u +
                     static_cast<uint64_t>(st.st_mtim.tv_nsec);
    uint64_t size = static_cast<uint64_t>(st.st_size);
    if (size != entered.file->file.size)
        return; /* changed since it was read */
    header_unit *found = nullptr;
    unit_registry &reg = registry_get();
    const char *entered_name = entered.file->name.c_str();
    /* down the header's decision tree, without the lock: each input tested
       once */
    unit_tree_node *node =
        unit_tree_root_of(reg, entered.device, entered.inode, size, mtime,
                          options.header_unit_key, false);
    while (node && !found) {
        for (unit_leaf *l = list_head(&node->leaves); l && !found; l = l->next)
            if (unit_texts_present(files, *l->unit))
                found = l->unit;
        for (unit_leaf *l = list_head(&node->partial); l && !found;
             l = l->next) {
            header_unit *u = l->unit;
            if (search_prefix_hash(u->search_depth) == u->search_hash &&
                unit_inputs_hold(*this, *u, entered_name) &&
                unit_texts_present(files, *u))
                found = u;
        }
        if (found || !__atomic_load_n(&node->has_test, __ATOMIC_ACQUIRE))
            break;
        uint64_t value = unit_test_value(*this, *node, entered_name);
        unit_tree_node *next = nullptr;
        for (unit_tree_edge *e = list_head(&node->edges); e; e = e->next)
            if (e->value == value)
                next = e->child;
        node = next;
    }
    header_unit *recording = nullptr;
    /* a pending flag (a macro replaced by nothing before the #include):
       a recording is not a unit if its first token takes it
       (unit_note_read); a replay needs a unit whose first token drops it */
    if (found && pending_flags && !found->entry_neutral) {
        counters().skipped[2]++;
        return;
    }
    if (!found) {
        pthread_mutex_lock(&reg.lock);
        recording = &reg.units.make();
        pthread_mutex_unlock(&reg.lock);
        recording->device = entered.device;
        recording->inode = entered.inode;
        recording->size = size;
        recording->mtime = mtime;
        recording->options = options.header_unit_key;
    }
    if (found) {
        counters().replayed++;
        counters().tokens_replayed += found->tokens.size();
        entered.file->unit = found;
        entered.file->unit_replayed = true;
        entered.replay = found;
        entered.replay_token = 0;
        entered.replay_event = 0;
        entered.replay_identifier = 0;
        entered.replay_neutral = found->entry_neutral;
        entered.guard_state = 0;
        entered.replay_identifiers =
            static_cast<uint32_t>(unit_replay_identifiers.size());
        uint32_t *ids =
            unit_replay_identifiers.extend(found->identifiers.size());
        for (size_t i = 0; i < found->identifiers.size(); i++)
            ids[i] = UINT32_MAX;
        entered.replay_files = static_cast<uint32_t>(unit_replay_files.size());
        source_location *bases = unit_replay_files.extend(found->files.size());
        for (size_t i = 0; i < found->files.size(); i++)
            bases[i] = UINT32_MAX;
        return;
    }
    counters().recorded++;
    entered.file->unit = recording;
    unit_frames.append({static_cast<uint32_t>(inclusions.size() - 1), recording,
                        unit_diagnostics_now(), true, 0, pushed_macros.size(),
                        1});
}

static size_t identity_hash(uint64_t device, uint64_t inode)
{
    uint64_t h =
        (device * 0x9e3779b97f4a7c15ull) ^ (inode * 0xc2b2ae3d27d4eb4full);
    return static_cast<size_t>(h ^ (h >> 29));
}

void preprocessor::identified_add(const source_files::entry &e)
{
    if (identified_slots.size() < 2 * (identified_count + 1)) {
        size_t size = 256;
        if (identified_slots.size())
            size = identified_slots.size() * 2;
        owned_array<uint32_t> old;
        old.resize(identified_slots.size());
        if (old.size())
            memcpy(old.data(), identified_slots.data(),
                   old.size() * sizeof(uint32_t));
        identified_slots.resize(size);
        memset(identified_slots.data(), 0, size * sizeof(uint32_t));
        for (uint32_t slot : old)
            if (slot) {
                const source_files::entry &o = files[slot - 1];
                size_t k = identity_hash(o.device, o.inode) & (size - 1);
                while (identified_slots[k])
                    k = (k + 1) & (size - 1);
                identified_slots[k] = slot;
            }
    }
    size_t mask = identified_slots.size() - 1;
    size_t k = identity_hash(e.device, e.inode) & mask;
    while (identified_slots[k])
        k = (k + 1) & mask;
    identified_slots[k] = e.index + 1;
    identified_count++;
}

/* the latest file opened with this identity and size (a file included
   twice without a guard is opened twice: the text is the same) */
const source_files::entry *
preprocessor::identified_find(uint64_t device, uint64_t inode, uint32_t size)
{
    if (identified_slots.empty())
        return nullptr;
    size_t mask = identified_slots.size() - 1;
    const source_files::entry *found = nullptr;
    for (size_t k = identity_hash(device, inode) & mask; identified_slots[k];
         k = (k + 1) & mask) {
        const source_files::entry &e = files[identified_slots[k] - 1];
        if (e.device == device && e.inode == inode && e.file.size == size &&
            (!found || e.index > found->index))
            found = &e;
    }
    return found;
}

/* the place of a unit's file in this translation unit */
static source_location unit_file_base(preprocessor &p, source_files &files,
                                      const header_unit &u,
                                      preprocessor::inclusion &in, uint16_t ref)
{
    source_location &base = p.unit_replay_files[in.replay_files + ref];
    if (base != UINT32_MAX)
        return base;
    const unit_file &f = u.files[ref];
    if (f.own) {
        base = in.file->base;
        return base;
    }
    const char *name = unit_string_text(u, f.name);
    if (f.identified) {
        if (const source_files::entry *e =
                p.identified_find(f.device, f.inode, f.size)) {
            base = e->base;
            return base;
        }
    }
    for (size_t i = files.size(); i-- > 0 && !f.identified;) {
        source_files::entry &e = files[i];
        if (e.scratch || e.file.size != f.size)
            continue;
        if (strlen(e.name.c_str()) != f.name.length ||
            memcmp(e.name.c_str(), name, f.name.length))
            continue;
        if (!e.text_hash)
            e.text_hash = fnv(e.file.physical_characters, e.file.size) | 1;
        if (e.text_hash == f.hash) {
            base = e.base;
            return base;
        }
    }
    /* not open here (the macro came from another copy of its header):
       opened for its text, so that spellings are right */
    owned_buffer path;
    vbuffer_append(path.get(), name, f.name.length);
    vbuffer_append(path.get(), "", 1);
    if (source_files::entry *e = files.open(path.data())) {
        e->identified = f.identified;
        e->device = f.device;
        e->inode = f.inode;
        if (f.identified)
            p.identified_add(*e);
        base = e->base;
        return base;
    }
    base = 0;
    return base;
}

/* the next token of the unit replayed at the top of the inclusion stack;
   false when an event entered a nested header or the unit ended: the
   caller reads on */
bool preprocessor::unit_replay_step(preprocessing_token &t)
{
    for (;;) {
        inclusion &in = inclusions.back();
        header_unit &u = *in.replay;
        /* the identifiers the recording looked up by now */
        while (in.replay_identifier < u.identifiers.size()) {
            const unit_identifier &e = u.identifiers[in.replay_identifier];
            if (e.first_event > in.replay_event ||
                e.first_token > in.replay_token)
                break;
            unit_replay_identifiers[in.replay_identifiers +
                                    in.replay_identifier] =
                identifier(unit_string_text(u, e.spelling), e.spelling.length);
            in.replay_identifier++;
        }
        const uint32_t *ids =
            unit_replay_identifiers.data() + in.replay_identifiers;
        if (in.replay_event < u.events.size() &&
            u.events[in.replay_event].at == in.replay_token) {
            unit_event e = u.events[in.replay_event++];
            switch (e.kind) {
            case unit_event_kind::define: {
                const unit_macro &um = u.macros[e.index];
                macro_definition m = um.definition;
                m.name = ids[m.name];
                m.location = unit_file_base(*this, files, u, in, um.file) +
                             um.definition.location;
                m.first_element = static_cast<uint32_t>(elements.size());
                for (uint32_t i = 0; i < um.definition.length; i++) {
                    const unit_element &ue =
                        u.elements[um.definition.first_element + i];
                    replacement_element re;
                    re.token = ue.token.token;
                    re.token.location =
                        unit_file_base(*this, files, u, inclusions.back(),
                                       ue.token.file) +
                        ue.token.token.location;
                    if (ue.token.expansion_file != unit_no_file)
                        re.token.expansion =
                            unit_file_base(*this, files, u, inclusions.back(),
                                           ue.token.expansion_file) +
                            ue.token.token.expansion;
                    if (re.token.kind == preprocessing_token_kind::identifier &&
                        re.token.identifier)
                        re.token.identifier = ids[re.token.identifier - 1] + 1;
                    re.parameter = ue.parameter;
                    elements.append(re);
                }
                m.first_parameter = static_cast<uint32_t>(parameters.size());
                for (uint32_t i = 0; i < um.definition.parameter_count; i++)
                    parameters.append(
                        ids[u.parameters[um.definition.first_parameter + i]]);
                int32_t previous = identifiers[m.name].macro;
                if (previous >= 0)
                    warn_unused_macro(previous);
                add_definition(m);
                break;
            }
            case unit_event_kind::undef: {
                uint32_t id = ids[e.index];
                int32_t m = identifiers[id].macro;
                if (m >= 0) {
                    warn_unused_macro(m);
                    identifiers[id].macro = -1;
                }
                break;
            }
            case unit_event_kind::include: {
                const unit_include &ui = u.includes[e.index];
                const char *header = unit_string_text(u, ui.header);
                source_location at =
                    unit_file_base(*this, files, u, in, ui.at_file) +
                    ui.at_offset;
                int32_t after = -1;
                if (ui.kind == directive_kind::include_next) {
                    preprocessing_token name;
                    name.location = at;
                    after = include_next_start(name);
                }
                owned_buffer path;
                int32_t directory;
                bool system;
                if (!find_header(header, ui.header.length, ui.angled, after,
                                 path, &directory, &system)) {
                    diagnostics.issue(diagnostic_id::err_pp_file_not_found, at)
                        .text(header, ui.header.length);
                    break;
                }
                size_t depth = inclusions.size();
                in.replay_neutral = ui.next_neutral;
                include_found(path.data(), directory, system, ui.kind, at, at,
                              header, ui.header.length);
                if (inclusions.size() != depth)
                    return false; /* the nested header is read first */
                break;
            }
            case unit_event_kind::system_header:
                in.file->system_header = true;
                break;
            case unit_event_kind::once:
                include_once();
                break;
            case unit_event_kind::scratch: {
                const unit_scratch &sc = u.scratches[e.index];
                source_files::entry &made = files.add_text(
                    "<scratch space>", unit_string_text(u, sc.text),
                    sc.text.length, true);
                unit_replay_files[in.replay_files + sc.file] = made.base;
                break;
            }
            case unit_event_kind::pragma: {
                const unit_pragma &up = u.pragmas[e.index];
                owned_array<preprocessing_token> tokens;
                for (uint32_t i = 0; i < up.count; i++) {
                    const unit_token &ut = u.elements[up.first + i].token;
                    preprocessing_token pt = ut.token;
                    pt.location = unit_file_base(*this, files, u,
                                                 inclusions.back(), ut.file) +
                                  ut.token.location;
                    if (ut.expansion_file != unit_no_file)
                        pt.expansion =
                            unit_file_base(*this, files, u, inclusions.back(),
                                           ut.expansion_file) +
                            ut.token.expansion;
                    if (pt.kind == preprocessing_token_kind::identifier &&
                        pt.identifier)
                        pt.identifier = ids[pt.identifier - 1] + 1;
                    tokens.append(pt);
                }
                source_location at =
                    unit_file_base(*this, files, u, inclusions.back(),
                                   up.at_file) +
                    up.at_offset;
                pragma_end = unit_file_base(*this, files, u, inclusions.back(),
                                            up.end_file) +
                             up.end_offset;
                execute_pragma(tokens.data(), tokens.size(), at);
                break;
            }
            case unit_event_kind::pending:
                pending_flags = true;
                pending_start_of_line = (e.index & 1) != 0;
                pending_white_space = (e.index & 2) != 0;
                break;
            case unit_event_kind::push_macro: {
                uint32_t id = ids[e.index];
                pushed_macros.append({id, identifiers[id].macro});
                break;
            }
            case unit_event_kind::pop_macro: {
                uint32_t id = ids[e.index];
                for (size_t i = pushed_macros.size(); i-- > 0;)
                    if (pushed_macros[i].name == id) {
                        identifiers[id].macro = pushed_macros[i].macro;
                        for (size_t k = i + 1; k < pushed_macros.size(); k++)
                            pushed_macros[k - 1] = pushed_macros[k];
                        pushed_macros.resize(pushed_macros.size() - 1);
                        break;
                    }
                break;
            }
            }
            continue;
        }
        if (in.replay_token < u.tokens.size()) {
            const unit_token &ut = u.tokens[in.replay_token++];
            t = ut.token;
            /* a pending flag from before the unit or a nested header: the
               recording had none there (unit_note_read), and the token
               read there was the file's at a line's start, which drops it */
            /* (the unit's own pending flags are in the recorded flags; a
               token always consumes them, as in next()) */
            pending_flags = false;
            in.replay_neutral = false;
            t.location = unit_file_base(*this, files, u, in, ut.file) +
                         ut.token.location;
            if (ut.expansion_file != unit_no_file)
                t.expansion = unit_file_base(*this, files, u, inclusions.back(),
                                             ut.expansion_file) +
                              ut.token.expansion;
            if (t.kind == preprocessing_token_kind::identifier && t.identifier)
                t.identifier = ids[t.identifier - 1] + 1;
            token_unit = &u;
            token_unit_index = in.replay_token - 1;
            return true;
        }
        /* the end: the file's guard, and what the file's last macro left
           to the next token */
        if (u.guarded)
            guarded_files.append({in.device, in.inode, ids[u.guard_name]});
        if (u.end_pending) {
            pending_flags = true;
            pending_start_of_line = u.end_start_of_line;
            pending_white_space = u.end_white_space;
        }
        unit_replay_identifiers.resize(in.replay_identifiers);
        unit_replay_files.resize(in.replay_files);
        inclusions.resize(inclusions.size() - 1);
        return false;
    }
}

} // namespace cplusplus
