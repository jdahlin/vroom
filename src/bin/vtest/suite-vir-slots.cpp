/*
 * The vir-slots suite: random functions that store to, load from and copy between a few small stack slots, also through
 * the address of one that a select or a block parameter chose, in a loop and on two paths that meet, run in VIR's interpreter before and after each pass that edits slots.  The suites' own functions
 * (vir-equiv) rarely mix the stores of several objects: a pass since removed, slot-lanes, lost one there (doc/CODEGEN-miscompiles.md).
 * A case is a pass list and a unit's number, so a failure names a case that reruns; --full runs more units.
 * A case whose last pass changes none of the unit's functions fails too: it would test nothing.
 */
#include "../virtest/virtest.h"
#include "check.h"
#include "collector.h"
#include "random.h"
#include <algorithm>
#include <array>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace vtest_suite
{

namespace
{

constexpr int FUNCTIONS = 400; /* of a unit */

/* (dead-stores and merge-stores find something in few of the functions, but in some of every unit) */
constexpr std::array<const char *, 11> passes = {
    "slot-address-loads",
    "slot-copies,slot-address-loads,promote,simplify",
    "slot-copies",
    "slot-halves",
    "pair-loads",
    "promote",
    "slot-forwarding",
    "dead-stores",
    "aggregate-copy",
    "slot-copies,promote",

    "slot-copies,pair-loads,slot-halves,promote,simplify"};

struct Access {
    const char *type = "";
    const char *load = "";
    const char *store = "";
    size_t size = 0;
};

constexpr std::array<Access, 6> accesses = {{
    {.type = "f32", .load = "4", .store = "4", .size = 4},
    {.type = "f64", .load = "8", .store = "8", .size = 8},
    {.type = "i32", .load = "4u", .store = "4", .size = 4},
    {.type = "i64", .load = "8u", .store = "8", .size = 8},
    {.type = "f32x4", .load = "4", .store = "4", .size = 16},
    {.type = "i64x2", .load = "8", .store = "8", .size = 16},
}};

/* the accesses a function uses, as places in the table; a function with few of them is one a pass can edit */
struct Profile {
    std::array<uint8_t, 6> access = {};
    size_t count = 0;
};
constexpr std::array<Profile, 9> profiles = {{
    {.access = {0}, .count = 1},
    {.access = {1}, .count = 1},
    {.access = {0, 1}, .count = 2},
    {.access = {1, 3}, .count = 2},
    {.access = {0, 1, 2, 3}, .count = 4},
    {.access = {0, 4}, .count = 2},
    {.access = {1, 4}, .count = 2},
    {.access = {1, 5}, .count = 2},
    {.access = {0, 1, 2, 3, 4, 5}, .count = 6},
}};

/* the values of each access's type that may be stored: two of the parameters', then the block's own */
struct Values {
    std::array<std::array<int, 32>, 6> value = {};
    std::array<size_t, 6> count = {};

    void add(size_t access, int v)
    {
        if (count[access] < value[access].size())
            value[access][count[access]++] = v;
    }
};

struct Writer {
    FILE *out = nullptr;
    Random random = {};
    Profile profile = {};
    std::array<size_t, 3> slot_size = {};
    size_t slots = 0;
    int next_value = 4;
    /* the value that is the address of one of two slots, 0: none; the bytes both have */
    int chosen = 0;
    size_t chosen_size = 0;
    size_t length = 15; /* about how many accesses a block has */

    size_t access_any()
    {
        return profile.access[random.below(profile.count)];
    }
    void store(size_t access, size_t slot, size_t offset, const Values &values)
    {
        fprintf(out, "  store.%s $%zu+%zu, v%d\n", accesses[access].store, slot,
                offset,
                values.value[access][random.below(values.count[access])]);
    }
    /* loads it and stores it through a pointer, where the runs are compared */
    int load(size_t access, size_t slot, size_t offset)
    {
        const int v = next_value++;
        fprintf(out, "  v%d:%s = load.%s $%zu+%zu\n", v, accesses[access].type,
                accesses[access].load, slot, offset);
        fprintf(out, "  store.%s v%zu, v%d\n", accesses[access].store,
                random.below(2), v);
        return v;
    }
    /* the address `offset` bytes from the chosen one, a value */
    int chosen_past(size_t offset)
    {
        if (!offset)
            return chosen;
        fprintf(out, "  v%d:ptr = ptradd v%d, %zu:i64\n", next_value, chosen,
                offset);
        return next_value++;
    }
    /* a load through the chosen address, or a copy from it to a slot or outside */
    void chosen_read()
    {
        constexpr std::array<size_t, 4> sizes = {8, 16, 16, 24};
        const size_t access = access_any(), size = accesses[access].size;
        const size_t bytes = sizes[random.below(sizes.size())];
        size_t to = slots; /* (outside) */
        if (random.below(2))
            to = random.below(slots);
        if (random.below(2)) {
            if (size > chosen_size)
                return;
            const int from =
                chosen_past(size * random.below(chosen_size / size));
            fprintf(out, "  v%d:%s = load.%s v%d\n  store.%s v1, v%d\n",
                    next_value, accesses[access].type, accesses[access].load,
                    from, accesses[access].store, next_value);
            next_value++;
            return;
        }
        if (bytes > chosen_size || (to < slots && bytes > slot_size[to]))
            return;
        const int from =
            chosen_past(8 * random.below((chosen_size - bytes) / 8 + 1));
        if (to <
            slots) /* (through memory of its own: the two may be the same slot) */
            fprintf(out,
                    "  memcpy v0, v%d, %zu:i64\n  memcpy $%zu, v0, %zu:i64\n",
                    from, bytes, to, bytes);
        else
            fprintf(out, "  memcpy v1, v%d, %zu:i64\n", from, bytes);
    }
    /* up to three units of 16 bytes filled lane by lane, their stores mixed */
    void units_fill(const Values &values)
    {
        struct Lane {
            size_t slot = 0, offset = 0;
        };
        std::array<Lane, 12> lanes = {};
        size_t count = 0;
        size_t access = access_any();
        if (accesses[access].size > 8)
            access = 1;
        const size_t units = 1 + random.below(3);
        for (size_t k = 0; k < units; k++) {
            const size_t slot = random.below(slots);
            if (slot_size[slot] < 16)
                continue;
            const size_t unit = 16 * random.below(slot_size[slot] / 16);
            for (size_t at = 0; at < 16; at += accesses[access].size)
                lanes[count++] = {.slot = slot, .offset = unit + at};
        }
        if (random.below(3))
            for (size_t k = count; k > 1; k--)
                std::swap(lanes[k - 1], lanes[random.below(k)]);
        for (size_t k = 0; k < count; k++)
            store(access, lanes[k].slot, lanes[k].offset, values);
    }
    void copy()
    {
        constexpr std::array<size_t, 5> sizes = {4, 8, 12, 16, 24};
        const size_t from = random.below(slots), to = random.below(slots);
        const size_t size = sizes[random.below(sizes.size())];
        if (from != to && size <= slot_size[from] && size <= slot_size[to])
            fprintf(out, "  memcpy $%zu, $%zu, %zu:i64\n", to, from, size);
    }
    /* a round of the loop reads the slot of its own whole, whose bytes from `written` are written behind the read:
       nothing has written them in the first round, where another value is taken for what they hold.
       Before it another slot is written by halves and read whole: a pass that replaces that read is writing the
       block again when it asks what writes the first slot */
    void late_round(int round, size_t written, size_t count,
                    const Values &values)
    {
        const size_t slot = slots;
        const int first = next_value++, read = next_value++,
                  taken = next_value++;
        store(1, slot + 1, 0, values);
        store(1, slot + 1, 8, values);
        fprintf(out, "  v%d:f64x2 = load.8 $%zu\n  store.8 v1, v%d\n",
                next_value, slot + 1, next_value);
        next_value++;
        fprintf(out, "  v%d:i32 = icmp.eq v%d, 0:i32\n", first, round);
        if (written == 8) {
            const int whole = next_value++;
            store(1, slot, 0, values);
            fprintf(out,
                    "  v%d:f64x2 = load.8 $%zu\n  v%d:f64 = vextract v%d, 1\n"
                    "  v%d:f64 = select v%d, v%d, v%d\n  store.8 v0, v%d\n",
                    whole, slot, read, whole, taken, first,
                    values.value[1][random.below(values.count[1])], read,
                    taken);
        } else {
            store(2, slot, 0, values);
            fprintf(out,
                    "  v%d:i64 = load.8u $%zu\n"
                    "  v%d:i64 = select v%d, 5:i64, v%d\n  store.8 v0, v%d\n",
                    read, slot, taken, first, read, taken);
        }
        operations(count, values);
        size_t access = 2;
        if (written == 8)
            access = 1;
        store(access, slot, written, values);
    }
    void operations(size_t count, Values values)
    {
        for (size_t k = 0; k < count; k++) {
            if (random.below(100) < 15) {
                units_fill(values);
                continue;
            }
            if (chosen && random.below(100) < 25) {
                chosen_read();
                continue;
            }
            const size_t slot = random.below(slots), access = access_any();
            const size_t size = accesses[access].size;
            if (size > slot_size[slot])
                continue;
            size_t step = size;
            if (random.below(100) < 5) /* (across two of its lanes) */
                step = 4;
            const size_t offset =
                step * random.below((slot_size[slot] - size) / step + 1);
            const size_t what = random.below(100);
            if (what < 62)
                store(access, slot, offset, values);
            else if (what < 92)
                values.add(access, load(access, slot, offset));
            else
                copy();
        }
    }
    void function(int number)
    {
        constexpr std::array<size_t, 6> sizes = {8, 16, 16, 24, 32, 48};
        Values values = {};

        next_value = 4;
        profile = profiles[random.below(profiles.size())];
        slots = 1 + random.below(slot_size.size());
        /* (in a short one a pass often has one thing to do, or finds that it has none) */
        length = 15;
        if (random.below(2))
            length = 2;
        fprintf(out, "func @f%d %%s {\n", number);
        for (size_t slot = 0; slot < slots; slot++) {
            slot_size[slot] = sizes[random.below(sizes.size())];
            fprintf(out, "  slot $%zu size %zu align 16\n", slot,
                    slot_size[slot]);
        }
        fprintf(out,
                "  slot $%zu size 16 align 16\n  slot $%zu size 16 align 16\n",
                slots, slots + 1);
        fputs("b0:\n  v0:ptr = param 0.0\n  v1:ptr = param 1.0\n"
              "  v2:i64 = param 2.0\n  v3:i32 = trunc v2\n",
              out);
        for (size_t access = 0; access < accesses.size(); access++)
            for (int pointer = 0; pointer < 2; pointer++) {
                fprintf(out, "  v%d:%s = load.%s v%d\n", next_value,
                        accesses[access].type, accesses[access].load, pointer);
                values.add(access, next_value++);
            }
        /* every byte is written before it can be read */
        for (size_t slot = 0; slot < slots; slot++) {
            const size_t access = access_any();
            const size_t size = accesses[access].size;
            if (random.below(2) || slot_size[slot] % size) {
                fprintf(out, "  memset $%zu, 0:i32, %zu:i64\n", slot,
                        slot_size[slot]);
                continue;
            }
            for (size_t at = 0; at < slot_size[slot]; at += size)
                store(access, slot, at, values);
        }
        const size_t first = random.below(slots);
        const size_t second = (first + 1) % slots;
        const size_t choice = random.below(4); /* 0: a select, 1: a parameter */
        chosen = 0;
        chosen_size = std::min(slot_size[first], slot_size[second]);
        operations(random.below(length), values);
        if (!choice) {
            chosen = next_value++;
            fprintf(out, "  v%d:ptr = select v3, $%zu, $%zu\n", chosen, first,
                    second);
            operations(random.below(length / 2), values);
        }
        /* (three rounds of a block: what it stores behind a load reaches the load) */
        if (random.below(2)) {
            const int round = next_value++;
            fprintf(out, "  br b4(0:i32)\nb4(v%d:i32):\n", round);
            const size_t late = random.below(3),
                         count = 1 + random.below(length);
            if (late)
                late_round(round, 4 * late, count, values);
            else
                operations(count, values);
            const int next = next_value++, more = next_value++;
            fprintf(out,
                    "  v%d:i32 = add v%d, 1:i32\n  v%d:i32 = icmp.slt v%d, "
                    "3:i32\n  brif v%d, b5, b6\nb5:\n  br b4(v%d)\nb6:\n",
                    next, round, more, next, more, next);
        }
        std::array<char, 32> argument = {}, other = {}, parameter = {};
        int joined = 0;
        if (choice == 1) {
            joined = next_value++;
            snprintf(argument.data(), argument.size(), "($%zu)", first);
            snprintf(other.data(), other.size(), "($%zu)", second);
            snprintf(parameter.data(), parameter.size(), "(v%d:ptr)", joined);
        }
        fputs("  brif v3, b1, b2\nb1:\n", out);
        operations(random.below(length + 2), values);
        fprintf(out, "  br b3%s\nb2:\n", argument.data());
        operations(random.below(length + 2), values);
        fprintf(out, "  br b3%s\nb3%s:\n", other.data(), parameter.data());
        if (joined) {
            chosen = joined;
            chosen_read();
        }
        operations(1 + random.below(length), values);
        for (size_t slot = 0; slot < slots; slot++) {
            const size_t access = access_any();
            const size_t size = accesses[access].size;
            for (size_t at = 0; at + size <= slot_size[slot]; at += size)
                load(access, slot, at);
        }
        fputs("  ret\n}\n", out);
    }
};

/* virtest on the text with these arguments: its status, and what it printed (malloc'ed) */
int virtest_text(std::initializer_list<const char *> options, const char *text,
                 size_t size, char **printed)
{
    std::array<char *, 8> arguments = {const_cast<char *>("virtest")};
    int count = 1;
    for (const char *option : options)
        arguments[static_cast<size_t>(count++)] = const_cast<char *>(option);
    size_t printed_size = 0;
    FILE *out = open_memstream(printed, &printed_size);
    const int status =
        virtest::run_text(count, arguments.data(), text, size, out, out);
    fclose(out);
    return status;
}

/* the text of the function that the report names first (malloc'ed) */
char *function_text(const char *unit, const char *report)
{
    const char *name = strstr(report, ": @f");
    if (!name)
        return text_dup("");
    char *head = text_format("func @f%d %%", atoi(name + 4));
    const char *from = strstr(unit, head);
    free(head);
    if (!from)
        return text_dup("");
    const char *end = strstr(from, "\n}\n");
    return text_format("%.*s", static_cast<int>(end + 3 - from), from);
}

char *judge_slots(void *, const Instance &instance)
{
    const int unit = atoi(instance.value("unit"));
    const char *list = instance.value("passes");
    char *text = nullptr, *printed = nullptr;
    size_t size = 0;
    Writer writer = {.out = open_memstream(&text, &size)};

    writer.random.state = static_cast<unsigned long long>(unit) * 1000003ULL;
    fprintf(writer.out,
            "; PASSES: canon,%s\n; CHANGES: yes\n"
            "vir 1\ntarget x86_64-linux\nsig %%s = (int, int, int) -> none\n",
            list);
    for (int k = 0; k < FUNCTIONS; k++)
        writer.function(k);
    fclose(writer.out);

    char *with_canon = text_format("canon,%s", list);
    char *failure = nullptr;
    if (virtest_text(
            {"--equiv", "--passes", with_canon, "--seeds", "3", "unit.vir"},
            text, size, &printed) != 0)
        failure =
            text_format("%.1500s\n%s", printed, function_text(text, printed));
    free(printed);
    printed = nullptr;
    if (!failure) {
        const char *last = list;
        if (const char *comma = strrchr(list, ','))
            last = comma + 1;
        char *line = text_format("; pass %s @", last);
        bool changed = false;
        virtest_text({"unit.vir"}, text, size, &printed);
        for (const char *at = printed; !changed && (at = strstr(at, line));
             at += strlen(line)) {
            const char *colon = strchr(at, ':');
            changed = colon && !strncmp(colon, ": changed", 9);
        }
        if (!changed)
            failure = text_format("%s changed none of %d functions:\n%.300s",
                                  last, FUNCTIONS, printed);
        free(line);
        free(printed);
    }
    free(with_canon);
    free(text);
    return failure;
}

int run_slots(const Host &, const Options &o)
{
    int units = 4;
    if (o.full)
        units = 100;
    Collector collector;
    common::vector<const char *> numbers;
    for (int i = 0; i < units; i++)
        numbers.push_back(text_format("%d", i));
    collector.test("slots")
        .parametrize("passes", passes.data(), static_cast<int>(passes.size()))
        .parametrize("unit", numbers.data(), static_cast<int>(numbers.size()));
    return collector_run("vir-slots", collector, judge_slots, nullptr, o, true);
}

Suite slots_suite = {
    .name = "vir-slots",
    .covers = "src/vir",
    .about = "random functions on stack slots run the same before and after "
             "each pass that edits slots (--full: more of them)",
    .run = run_slots};
SuiteRegistration slots_registration(&slots_suite);

} // namespace

} // namespace vtest_suite
