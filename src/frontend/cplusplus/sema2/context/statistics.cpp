/*
 * statistics.cpp: -fcxx-analysis-statistics (doc/PLAN-sema2.md, "Measurements"):
 * what the model's handles and storage's records cost, and how many records
 * a translation unit made.  `vtest sema2-model` reads it.
 *
 * Sizes are observations: printed, compared across commits by hand, never
 * a test's threshold, since a new rule may rightly grow a record.  The
 * invariants are static_asserts, in invariants.cpp.
 */
module;

#include <bit>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

module cplusplus;

import :internal;
import :context;

extern "C++" {

namespace cplusplus::sema2
{

namespace
{

template <typename T> void representation(int fd, const char *name)
{
    dprintf(fd, "analysis-statistics: representation\t%s\t%zu\t%zu\n", name,
            sizeof(T), alignof(T));
}

template <typename I, typename R>
void table(int fd, const char *name, const Table<I, R> &t)
{
    /* persistent growths: a table doubles from 16 records (exactly what it
       needs, below 1024, under ASan), so its room says how often it grew;
       realloc may have grown some in place, and temporary arrays are not
       counted */
    uint32_t growths = 0;
    if (t.room())
        growths = static_cast<uint32_t>(std::bit_width(t.room() / 16));
    dprintf(fd, "analysis-statistics: table\t%s\t%u\t%u\t%zu\t%u\n", name,
            t.size(), t.room(), sizeof(R), growths);
}

/* a name index: its slots */
static void name_index(int fd, const char *name,
                       const Storage::NameIndex &names)
{
    uint32_t room = names.bucket_count();
    uint32_t growths = 0;
    if (room)
        growths = static_cast<uint32_t>(std::bit_width(room / 16));
    dprintf(fd, "analysis-statistics: table\t%s\t%u\t%u\t%zu\t%u\n", name,
            names.size(), room, names.slot_size(), growths);
}

/* temporary growths: the scratch's allocations, apart from the tables'
   (bounded by the deepest nesting met, not by the program's size) */
void scratch_line(int fd, const Scratch &scratch)
{
    dprintf(fd, "analysis-statistics: scratch\tbytes\t%u\t%u\n", scratch.room(),
            scratch.growths());
}

} // namespace

void Context::print_statistics(int fd, const Measurement &analysis) const
{
    dprintf(fd, "analysis-statistics: time\t%.6f\t%llu\n", analysis.seconds,
            static_cast<unsigned long long>(analysis.instructions));
    /* every heap call of the interval: the tables' growths, the scratch
       stacks', and any other temporary's */
    dprintf(fd, "analysis-statistics: heap\t%llu\n",
            static_cast<unsigned long long>(analysis.allocations));
    representation<Declaration>(fd, "Declaration");
    representation<Function>(fd, "Function");
    representation<Variable>(fd, "Variable");
    representation<Scope>(fd, "Scope");
    representation<Expression>(fd, "Expression");
    representation<Statement>(fd, "Statement");
    representation<Type>(fd, "Type");
    representation<Name>(fd, "Name");
    representation<Location>(fd, "Location");
    representation<Optional<Declaration>>(fd, "Optional<Declaration>");
    representation<Optional<Type>>(fd, "Optional<Type>");
    representation<Optional<DeclarationIndex>>(fd,
                                               "Optional<DeclarationIndex>");
    representation<Run<ExpressionIndex>>(fd, "Run<ExpressionIndex>");
    representation<DeclarationDetail>(fd, "DeclarationDetail");
    representation<Parameter>(fd, "Parameter");
    representation<ParameterRecord>(fd, "ParameterRecord");
    representation<StoredType>(fd, "StoredType");
    representation<CompoundTypeRecord>(fd, "CompoundTypeRecord");
    representation<FunctionParameters>(fd, "FunctionParameters");
    representation<TemplateParameter>(fd, "TemplateParameter");
    representation<Storage::ExpressionRecord>(fd, "ExpressionRecord");
    representation<Storage::StatementRecord>(fd, "StatementRecord");
    representation<Storage::DeclarationRecord>(fd, "DeclarationRecord");
    representation<Storage::ScopeRecord>(fd, "ScopeRecord");
    representation<Storage::NamespaceRecord>(fd, "NamespaceRecord");
    representation<Storage::ClassRecord>(fd, "ClassRecord");
    representation<Storage::TemplateRecord>(fd, "TemplateRecord");
    representation<Storage::FunctionRecord>(fd, "FunctionRecord");
    representation<Storage::RareFunctionRecord>(fd, "RareFunctionRecord");
    representation<Storage::VariableRecord>(fd, "VariableRecord");
    representation<Context>(fd, "Context");
    table(fd, "expressions", storage.expressions);
    table(fd, "statements", storage.statements);
    table(fd, "statement_lists", storage.statement_lists);
    table(fd, "variable_lists", storage.variable_lists);
    table(fd, "expression_lists", storage.expression_lists);
    table(fd, "trait_arguments", storage.trait_arguments);
    table(fd, "declarations", storage.declarations);
    table(fd, "functions", storage.functions);
    table(fd, "rare functions", storage.rare_functions);
    table(fd, "parameters", storage.parameters);
    table(fd, "variables", storage.variables);
    table(fd, "scopes", storage.scopes);
    name_index(fd, "names", storage.names);
    table(fd, "labels", storage.labels);
    table(fd, "assemblies", storage.assemblies);
    table(fd, "assembly parts", storage.assembly_parts);
    table(fd, "properties", storage.properties);
    table(fd, "namespaces", storage.namespaces);
    table(fd, "templates", storage.templates);
    table(fd, "classes", storage.classes);
    table(fd, "enumerations", storage.enumerations);
    table(fd, "enumerators", storage.enumerators);
    table(fd, "template_parameters", storage.template_parameters);
    table(fd, "compound_types", storage.compound_types.table());
    /* the compound types' index: its slots, 4 bytes each
       (type-interner.h) */
    {
        uint32_t room = storage.compound_types.room();
        uint32_t growths = 0;
        if (room)
            growths = static_cast<uint32_t>(std::bit_width(room / 16));
        dprintf(fd,
                "analysis-statistics: "
                "table\tcompound_type_index\t%u\t%u\t%zu\t%u\n",
                storage.compound_types.size(), room, size_t{4}, growths);
    }
    scratch_line(fd, scratch);
}

} // namespace cplusplus::sema2

} // extern "C++"
