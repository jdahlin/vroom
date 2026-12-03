/* A TableGen evaluator: reads LLVM's .td files (classes, multiclasses, let,
 * foreach, defvar, defset, dags, bits) into records whose fields resolve
 * lazily, the way llvm-tblgen's records do.  A host tool for the bindings
 * generator (doc/PLAN-instruction-bindings.md); it needs no LLVM.
 *
 * Model.  A record is a list of layers: one per class it inherits (each with
 * the scope that binds that class's template arguments) and its own body.
 * A field's value is found on demand by walking the layers, so a `let` in a
 * derived class or an outer `let ... in` changes every field computed from
 * it, and nothing is copied per record. */
#ifndef VCC_TOOLS_TABLEGEN_H
#define VCC_TOOLS_TABLEGEN_H

#include <cstdint>
#include <deque>
#include <filesystem>
#include <map>
#include <memory>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace tablegen
{
namespace fs = std::filesystem;

struct Error : std::runtime_error {
    using std::runtime_error::runtime_error;
};

struct Type {
    enum Kind { bit, integer, string, code, bits, list, dag, record };
    Kind kind = integer;
    unsigned width = 0;            /* bits<N> */
    const Type *element = nullptr; /* list<T> */
    std::string name;              /* class name */
};

struct Expr;
struct Scope;

/* a bit or list range: start, and end (null: a single index) */
struct Range {
    const Expr *start = nullptr;
    const Expr *end = nullptr;
};

struct Expr {
    enum Kind {
        unset,
        integer,
        string,
        code,
        var,
        bits,
        list,
        dag,
        op,
        slice,   /* args[0]{ranges} */
        index,   /* args[0][ranges] */
        field,   /* args[0].text */
        paste,   /* args[0] # args[1] */
        instance /* Class<args>: an anonymous record */
    };
    Kind kind = unset;
    int64_t number = 0;
    unsigned width =
        0; /* integer: 0b literal of this many digits is bits<width> */
    std::string text; /* string, code, variable, operator or field name */
    std::vector<const Expr *> args;
    std::vector<std::string> names; /* dag: names[i] names args[i] */
    std::vector<Range> ranges;
    const Type *type = nullptr; /* list<T> literal, !op<T> */
    unsigned line = 0;
};

struct Scope;
struct Record;

struct VarBit {
    std::string name; /* the bits field this unset bit stands for */
    int index = 0;
};

struct Value {
    enum Kind { unset, integer, string, bits, list, dag, reference };
    Kind kind = unset;
    int64_t number = 0;
    std::string text;
    std::vector<int8_t> bit_values; /* bits: index 0 is the LSB; -1 unset */
    std::vector<VarBit> bit_vars;   /* empty, or one per bit (name "": none) */
    std::vector<Value> elements;    /* list items; dag: operator, arguments */
    std::vector<std::string> names; /* dag: names[i] names elements[i] */
    const Record *record = nullptr;
};

struct FieldStmt {
    enum Kind { declaration, let, defvar };
    Kind kind = declaration;
    const Type *type = nullptr;
    std::string name;
    std::vector<Range> ranges; /* let Name{ranges} = value */
    const Expr *value = nullptr;
};

struct ClassDef;

struct ParentRef {
    std::string name;
    std::vector<const Expr *> args;
    std::vector<std::string> names; /* named arguments: names[i] or "" */
    const ClassDef *cls = nullptr;  /* class parents: resolved when parsed */
};

struct Param {
    std::string name;
    const Type *type = nullptr;
    const Expr *fallback = nullptr;
};

struct ClassDef {
    std::string name;
    std::vector<Param> params;
    std::vector<ParentRef> parents;
    std::vector<FieldStmt> fields;
    std::unordered_map<std::string, std::vector<unsigned>> index;
    std::string location;
    const struct LetFrame *lets =
        nullptr;            /* the `let ... in` it was defined in */
    Scope *scope = nullptr; /* the scope it was defined in */
    size_t time = SIZE_MAX; /* records made by then */
};

struct Stmt;

struct MultiClass {
    std::string name;
    Scope *scope = nullptr;                /* the scope it was defined in */
    size_t time = SIZE_MAX;                /* records made by then */
    const struct LetFrame *lets = nullptr; /* the lets around its definition */
    std::vector<Param> params;
    std::vector<ParentRef> parents; /* multiclasses */
    std::vector<const Stmt *> body;
};

struct LetBinding {
    std::string name;
    std::vector<Range> ranges;
    const Expr *value = nullptr;
};

struct Stmt {
    enum Kind {
        def,
        defm,
        let,
        foreach,
        defvar,
        defset,
        conditional,
        classdef,
        multiclassdef,
        include
    };
    Kind kind = def;
    const Expr *name = nullptr;     /* def, defm, defvar, foreach variable */
    const ClassDef *body = nullptr; /* def, classdef */
    const MultiClass *multiclass = nullptr; /* multiclassdef */
    std::vector<ParentRef> parents;         /* defm */
    std::vector<LetBinding> lets;           /* let */
    std::vector<const Stmt *> block;
    std::vector<const Stmt *> other; /* conditional: the else branch */
    std::string variable;            /* foreach, defvar, defset */
    const Expr *list = nullptr;      /* foreach, defvar */
    const Type *type = nullptr;      /* defset */
    unsigned line = 0;
    const std::string *file = nullptr;
};

struct Binding {
    std::string name;
    const Expr *expr = nullptr; /* thunk: evaluated in `scope` on first use */
    Scope *scope = nullptr;
    const Type *type = nullptr;      /* converted to this when resolved */
    const Record *context = nullptr; /* its late-bound fields (thunks) */
    Value value;
    bool resolved = false;
    bool active = false;
};

struct Scope {
    Scope *parent = nullptr;
    bool file_level = false; /* a file's top level */
    /* records made before this site are visible from it (as at parse time) */
    size_t time = SIZE_MAX;
    std::vector<Binding> bindings;
};

struct LetFrame {
    const LetFrame *outer = nullptr;
    LetBinding binding;
    Scope *scope = nullptr;
};

struct Layer {
    const ClassDef *cls = nullptr;
    Scope *scope = nullptr;
};

struct Record {
    std::string name;
    std::vector<Layer> layers;
    std::vector<const ClassDef *> classes; /* all superclasses, base first */
    size_t index = 0;                      /* its place in the order made */
    const LetFrame *lets = nullptr;        /* innermost: lets around the def */
    const LetFrame *site_lets = nullptr; /* lets around the defm that made it */
    size_t own = 0;                      /* index of the body's layer */
    std::string location;
    bool anonymous = false;
    mutable std::unordered_map<std::string, Value> cache;
    mutable std::set<std::string> resolving;
};

struct ExecContext {
    Scope *scope = nullptr;
    const LetFrame *lets = nullptr;
    const LetFrame *site_lets = nullptr; /* the defm's, applied after `lets` */
    bool in_multiclass = false;
    std::string prefix; /* the defm's name inside a multiclass */
    /* classes a defm adds to every record it makes, with their argument scope */
    std::vector<std::pair<const ParentRef *, Scope *>> extra;
};

class Database
{
  public:
    std::vector<fs::path> include_dirs; /* also tried: the including file's */
    std::set<std::string> defines;      /* #ifdef names */
    bool skip_missing_includes = false; /* an include not found is ignored */

    /* parse and execute a file (and what it includes) */
    void read(const fs::path &path);

    const Record *find(const std::string &name) const;
    const std::vector<const Record *> &records() const
    {
        return order;
    }
    bool derives(const Record &record, std::string_view class_name) const;
    const ClassDef *find_class(const std::string &name) const;

    /* the resolved value of a field; throws Error when there is none */
    Value field(const Record &record, const std::string &name) const;
    bool has_field(const Record &record, const std::string &name) const;
    std::vector<std::string> field_names(const Record &record) const;

    Value eval(const Expr &expr, Scope *scope, const Record *record) const;

    Database();
    ~Database();

  private:
    friend class Parser;
    friend struct Interpreter;
    friend struct Evaluator;
    std::deque<Expr> expressions;
    std::deque<Type> types;
    std::deque<ClassDef> class_defs;
    std::deque<MultiClass> multiclass_defs;
    std::deque<Stmt> statements;
    mutable std::deque<Scope> scopes;
    std::deque<LetFrame> let_frames;
    mutable std::deque<Record> record_store;
    std::deque<std::string> sources;
    std::deque<std::string> file_names;
    std::unordered_map<std::string, ClassDef *> classes;
    std::unordered_map<std::string, MultiClass *> multiclasses;
    mutable std::unordered_map<std::string, Record *> by_name;
    mutable std::vector<const Record *> order;
    std::vector<std::pair<const Type *, std::vector<Value> *>> defsets;
    std::set<fs::path> active_files;
    Scope *root = nullptr;
    mutable unsigned anonymous_count = 0;

    Scope *new_scope(Scope *parent) const;
    void run(const std::vector<const Stmt *> &statements, ExecContext &context);
    const LetFrame *combine_lets(const LetFrame *base, const LetFrame *added);
    void execute(const Stmt &statement, ExecContext &context);
    void define(const Stmt &statement, ExecContext &context);
    void define_multiclass(const Stmt &statement, ExecContext &context);
    void instantiate_multiclass(const ParentRef &parent,
                                const std::string &name, ExecContext &context,
                                Scope *argument_scope,
                                const std::string &location);
    void inherit(Record &record, const ClassDef &cls,
                 const std::vector<const Expr *> &args,
                 const std::vector<std::string> &names, Scope *argument_scope,
                 const Record *context);
    std::string record_name(const Expr *name, ExecContext &context);
    Value lookup(const std::string &name, Scope *scope,
                 const Record *record) const;
    bool try_lookup(const std::string &name, Scope *scope, const Record *record,
                    Value &result) const;
    Value resolve_field(const Record &record, const std::string &name) const;
    Value convert(Value value, const Type &type) const;
    Value resolve_binding(Scope *scope, size_t index,
                          const Record *record) const;
    std::vector<unsigned> positions(const std::vector<Range> &ranges,
                                    Scope *scope, const Record *record) const;
};

} // namespace tablegen

#endif
