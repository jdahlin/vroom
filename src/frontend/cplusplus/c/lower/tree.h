/*
 * tree.h: C's tree as the lowering reads it: a view for each kind of node, whose members have the names and
 * types of what they are.  The one file of c/lower/ that knows which of Node's a, b, c and aux holds what.
 */
#pragma once

#include <stdint.h>
#include <string_view>

#include "common/vector.h"
#include "port/intern.h"
#include "frontend/cplusplus/c/cc.h"
#include "frontend/cplusplus/c/unit.h"

namespace cc::lower
{

/* a symbol of the unit, a label of a function */
enum class SymbolId : uint32_t {};
enum class LabelId : uint32_t {};

/* a node of the unit's tree, or none */
class Tree
{
  public:
    Tree() = default;
    Tree(const Unit *tree_unit, uint32_t node_index)
        : unit(tree_unit), index(node_index)
    {
    }
    explicit operator bool() const
    {
        return index != 0;
    }
    AstNodeKind kind() const
    {
        return node().op;
    }
    AstQualifiedType type() const
    {
        return node().ty;
    }
    uint32_t location() const
    {
        return node().loc;
    }
    bool is_lvalue() const
    {
        return node().flags & AstNodeFlagLvalue;
    }
    /* for what of the front end and the code generator takes a node's number */
    uint32_t number() const
    {
        return index;
    }

  protected:
    const Node &node() const
    {
        return unit->nodes[index];
    }
    Tree at(uint32_t node_index) const
    {
        return {unit, node_index};
    }
    Tree listed(uint32_t place) const
    {
        return at(unit->lists[place]);
    }

    const Unit *unit{};
    uint32_t index = 0;
};

/* nodes in a row of the unit's lists */
class TreeList
{
  public:
    TreeList(const Unit *tree_unit, uint32_t place, uint32_t node_count)
        : unit(tree_unit), first_place(place), count(node_count)
    {
    }
    uint32_t size() const
    {
        return count;
    }
    Tree operator[](uint32_t i) const
    {
        return {unit, unit->lists[first_place + i]};
    }
    TreeList first(uint32_t n) const
    {
        return {unit, first_place, n};
    }

  private:
    const Unit *unit;
    uint32_t first_place, count;
};

/* ---------------- expressions ---------------- */

struct NumberTree : Tree {
    I128 value() const
    {
        return unit->ipool[node().a];
    }
};
struct FloatNumberTree : Tree {
    double value() const
    {
        return unit->fpool[node().a];
    }
};
struct StringTree : Tree {
    uint32_t string() const
    {
        return node().a;
    }
};
struct VariableTree : Tree {
    SymbolId symbol() const
    {
        return SymbolId{node().a};
    }
};
struct MemberTree : Tree {
    Tree object() const
    {
        return at(node().a);
    }
    const Tag &record() const
    {
        return unit->types.tags[node().b];
    }
    const Field &field() const
    {
        return record().f[node().c];
    }
};
/* pointer[index]; of a vector of bits, one of its bits */
struct IndexTree : Tree {
    Tree pointer() const
    {
        return at(node().a);
    }
    Tree subscript() const
    {
        return at(node().b);
    }
    bool is_bit() const
    {
        return node().aux == 1;
    }
};
struct CallTree : Tree {
    Tree callee() const
    {
        return at(node().a);
    }
    TreeList arguments() const
    {
        return {unit, node().b, node().c};
    }
    bool is_musttail() const
    {
        return node().aux == AstCallMusttail;
    }
};
struct BuiltinTree : Tree {
    BuiltinId builtin() const
    {
        return node().builtin_id();
    }
    TreeList arguments() const
    {
        return {unit, node().b, node().c};
    }
};
struct CastTree : Tree {
    AstCastKind cast() const
    {
        return node().cast_kind();
    }
    Tree operand() const
    {
        return at(node().a);
    }
};
/* Address, Dereference, the increments, VaArg */
struct OperandTree : Tree {
    Tree operand() const
    {
        return at(node().a);
    }
};
struct UnaryTree : OperandTree {
    int token() const
    {
        return node().aux;
    }
};
/* Comma, LogicalAnd, LogicalOr, Complex */
struct PairTree : Tree {
    Tree left() const
    {
        return at(node().a);
    }
    Tree right() const
    {
        return at(node().b);
    }
};
/* l, r */
struct CommaTree : PairTree {
    /* the front end's fabs: temporary = x, then the sign bit of its bytes cleared */
    bool is_absolute() const
    {
        return node().aux & AstNodeCommaFpNonnegative;
    }
};
struct BinaryTree : PairTree {
    int token() const
    {
        return node().aux;
    }
};
struct AssignTree : PairTree {
    bool is_compound() const
    {
        return node().aux != 0;
    }
    int token() const
    {
        return node().aux;
    }
};
struct ConditionalTree : Tree {
    Tree condition() const
    {
        return at(node().a);
    }
    /* none: [ext:gnu_conditional_omitted], the condition's own value */
    Tree yes() const
    {
        return at(node().b);
    }
    Tree no() const
    {
        return at(node().c);
    }
};
struct CompoundLiteralTree : Tree {
    Tree initializer() const
    {
        return at(node().a);
    }
    SymbolId object() const
    {
        return SymbolId{node().b};
    }
};

/* { ... }, every subobject that it does not name zero */
struct InitializerTree : Tree {
    enum class Of : uint8_t { Record, Array, Union };
    Of of() const
    {
        return static_cast<Of>(node().aux);
    }
    uint32_t size() const
    {
        return node().c;
    }
    /* of a record: field i's, or none; a union's one field is the only one to ask of */
    Tree field_value(uint32_t i) const
    {
        return listed(node().b + i);
    }
    uint32_t union_field() const
    {
        return node().a;
    }
    /* of an array: the elements first to last are each `value` */
    struct Elements {
        uint64_t first = 0, last = 0;
        Tree value;
    };
    Elements elements(uint32_t i) const
    {
        const uint32_t *words = &unit->lists[node().b + 3 * i];
        return {.first = words[0], .last = words[1], .value = at(words[2])};
    }
};

/* ---------------- statements ---------------- */

/* a function's body: a block that also has the parameters */
struct BodyTree : Tree {
    /* AstBodyFlag* */
    uint8_t flags() const
    {
        return node().flags;
    }
    uint32_t parameter_count() const
    {
        return node().aux;
    }
    SymbolId parameter(uint32_t i) const
    {
        return SymbolId{unit->lists[node().a + i]};
    }
};

struct BlockTree : Tree {
    TreeList statements() const
    {
        return {unit, node().b, node().c};
    }
};
struct DeclarationTree : Tree {
    /* the initializer evaluates the sizes in the variable's type */
    bool has_lengths_from_initializer() const
    {
        return node().aux == 1;
    }
    SymbolId symbol() const
    {
        return SymbolId{node().a};
    }
    Tree initializer() const
    {
        return at(node().b);
    }
};
struct IfTree : Tree {
    Tree condition() const
    {
        return at(node().a);
    }
    Tree yes() const
    {
        return at(node().b);
    }
    Tree no() const
    {
        return at(node().c);
    }
};
/* While, Do, Switch */
struct ConditionBodyTree : Tree {
    Tree condition() const
    {
        return at(node().a);
    }
    Tree body() const
    {
        return at(node().b);
    }
};
struct ForTree : Tree {
    Tree initialization() const
    {
        return at(node().a);
    }
    /* none: always true */
    Tree condition() const
    {
        return at(node().b);
    }
    Tree step() const
    {
        return listed(node().c);
    }
    Tree body() const
    {
        return listed(node().c + 1);
    }
};
struct CaseTree : Tree {
    I128 low() const
    {
        return unit->ipool[node().a];
    }
    I128 high() const
    {
        return unit->ipool[node().b];
    }
    Tree statement() const
    {
        return at(node().c);
    }
};
/* Default, Label: the statement after the label */
struct LabelledTree : Tree {
    LabelId label() const
    {
        return LabelId{node().a};
    }
    Tree statement() const
    {
        return at(node().c);
    }
};
struct GotoTree : Tree {
    LabelId label() const
    {
        return LabelId{node().a};
    }
};
class AssemblyTree : public Tree
{
  public:
    /* the code generator's number for the statement */
    uint32_t statement() const
    {
        return node().a;
    }
    uint32_t operand_count() const
    {
        return written().nout + written().nin;
    }
    /* (the outputs are the first) */
    bool is_output(uint32_t i) const
    {
        return i < written().nout;
    }
    Tree operand(uint32_t i) const
    {
        return at(written().ops[i].expr);
    }
    const char *constraint(uint32_t i) const
    {
        return string(written().ops[i].constraint);
    }
    std::string_view name(uint32_t i) const
    {
        const uint32_t name = written().ops[i].name;
        if (!name)
            return {};
        return {port::intern_ents[name].s, port::intern_ents[name].len};
    }
    const char *text() const
    {
        return string(written().tmpl);
    }
    uint32_t clobber_count() const
    {
        return written().nclob;
    }
    const char *clobber(uint32_t i) const
    {
        return string(written().clob[i]);
    }
    uint32_t label_count() const
    {
        return written().nlabel;
    }
    LabelId label(uint32_t i) const
    {
        return LabelId{written().labels[i]};
    }

  private:
    const AstAsmStatement &written() const
    {
        return unit->asms[node().a];
    }
    const char *string(uint32_t number) const
    {
        return number ? unit->strs[number - 1].s : "";
    }
};
/* Expression, Return: none where a return has no value */
/* sizeof of a variable length array, or of its type */
struct SizeofTree : Tree {
    Tree operand() const
    {
        return at(node().a);
    }
    AstQualifiedType of() const
    {
        return node().b;
    }
    /* the sizes in the type's name are evaluated here */
    bool captures() const
    {
        return node().aux == 1;
    }
};
struct ValueTree : Tree {
    Tree value() const
    {
        return at(node().a);
    }
};

/* `tree`, whose kind is one that View is for, as a View */
template <class View> View as(Tree tree)
{
    return View{tree};
}

} // namespace cc::lower
