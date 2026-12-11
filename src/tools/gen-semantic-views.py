#!/usr/bin/env python3
"""Generate the typed views of the semantic tree's nodes.

Writes src/include/frontend/cplusplus/semantic-views.inc, which
src/include/frontend/cplusplus/sema.h includes: per node kind a view,
SemanticView<SemanticNode::Kind::X> (SemanticNode::as<...>()), whose
accessors name the fields that kind has, and the mask of its fields a to d
that hold a child node, for walks over any kind; semantic-kinds.inc says what
each field means.

A field is "name:slot" with slot one of
  a b c d     a child node
  #a .. #d    a number kept in that slot, no child
  ~a .. ~d    a node kept in that slot, not walked as a child
  ?b          a bool kept in that slot
  &a &b       an entity
  op          the op byte
  value       the 64-bit value
  type        the computation type (kept in d)
  list        first and count (kept in c and d): name_first(), name_count()
  vlist       a list kept in value, of a kind that uses c and d
and "slot@shift.width" (after #, ? or alone, slot op, value, c) some bits of
it.

Usage: src/tools/gen-semantic-views.py [--check]
"""
import os
import re
import sys

R = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
OUT = os.path.join(R, 'src', 'include', 'frontend', 'cplusplus', 'semantic-views.inc')
KINDS = os.path.join(R, 'src', 'frontend', 'cplusplus', 'sema', 'semantic-kinds.inc')

VIEWS = {
    'Constant': 'constant:value',
    'StringLiteral': '',
    'Entity': 'entity:&a forwarded:?op',
    'Conversion': 'operand:a base_subobject:&b offset:value',
    'VectorShuffle': 'left:a right:b builtin:op lanes:list',
    'ComplexValue': 'real:a imaginary:b',
    'ComplexPart': 'operand:a part:op',
    'CompoundLiteral': 'initializer:a',
    'Unary': 'operand:a',
    'Address': 'operand:a',
    'Indirection': 'operand:a',
    'Increment': 'operand:a',
    'Binary': 'left:a right:b',
    'LogicalAnd': 'left:a right:b',
    'LogicalOr': 'left:a right:b',
    'Assignment': 'left:a right:b initializes:?c@0.1 member_store:?c@1.1 computation:type',
    'Conditional': 'condition:a when_true:b when_false:c omitted_operand:d',
    'Comma': 'left:a right:b',
    'Call': 'callee:a object:b virtual_call:?op@0.1 right_first:?op@1.1 arguments:list',
    'Subscript': 'base:a index:b index_first:?op',
    'Member': 'object:a member:&b accessed_through:#c',
    'BoundMemberFunction': 'object:a member:&b accessed_through:#c',
    'MemberPointer': 'member:&a',
    'MemberPointerAccess': 'object:a pointer:b',
    'Zero': '',
    'InitializerList': 'union_member:&a elements:list parenthesized:?op',
    'DefaultMemberInitializer': 'initializer:a this_object:&b',
    'BindReference': 'operand:a',
    'Construct': 'object:a constructor:&b zeroes_first:?op arguments:list',
    'Destroy': 'object:a destructor:&b virtual_call:?c',
    'NewObject': 'allocation:a initialization:b element_count:d deallocation:~c cookie:value@0.32 may_return_null:?value@63.1',
    'Allocated': '',
    'ArrayCount': '',
    'ArraySize': 'elements:a element_size:value cookie:#d',
    'ArrayIndex': '',
    'DeleteObject': 'operand:a destruction:b deallocation:c virtual_destructor:value@0.32 cookie:#value@32.32 allocated:type',
    'ThrowException': 'initialization:a thrown:type has_operand:?value',
    'ExceptionObject': '',
    'VaArg': 'list:a',
    'LabelAddress': 'identifier:value',
    'GnuAsmOperand': 'expression:a symbolic_name:#b output:value',
    'SourceLocation': 'builtin:op function:&b',
    'PredefinedName': 'form:op function:&b',
    'DefaultArgument': 'initializer:a function:&b',
    'VtablePointerStore': 'object:a of_class:&b',
    'VariableSize': 'array:type',
    'Block': 'statements:list',
    'ExpressionStatement': 'expression:a materializes:?c variant:#d',
    'DeclarationStatement': 'variable:&a initializer:b',
    'Declarations': 'declarations:list',
    'IfStatement': 'condition:a substatement:b otherwise:c init:d mode:op selected:value',
    'WhileStatement': 'condition:a substatement:b',
    'DoStatement': 'substatement:a condition:b',
    'ForStatement': 'init:a condition:b step:c substatement:d',
    'ArrayLoop': 'substatement:a backwards:?b elements:value',
    'SwitchStatement': 'condition:a substatement:b constant_condition:c init:d',
    'CaseLabel': 'substatement:a range_end:b low:value',
    'StatementExpression': 'substatement:a result:b',
    'DefaultLabel': 'substatement:a',
    'IdentifierLabel': 'substatement:a identifier:value',
    'GotoStatement': 'identifier:value written_computed:op',
    'IndirectGotoStatement': 'address:a',
    'BreakStatement': '',
    'ContinueStatement': '',
    'ReturnStatement': 'operand:a musttail:op',
    'GnuAsmStatement': 'operands:list labels_first:#a clobbers_first:#b flags:value@0.32 outputs:#value@32.16 clobbers_count:#value@48.16',
    'TryStatement': 'block:a handlers:list',
    'Handler': 'declaration:a block:c caught:type',
    'AssumeStatement': 'condition:a',
    'NullStatement': '',
    'ConditionDeclaration': 'declaration:a condition:b',
    'FunctionBody': 'block:a member_initializers:b destructions:c handlers:d parameters:vlist',
}


def bits(slot):
    """a "[#?]slot@shift.width" as (prefix, member, shift, width), or None"""
    m = re.fullmatch(r'([#?]?)(op|value|[abcd])@(\d+)\.(\d+)', slot)
    if not m:
        return None
    member = 'n.' + m[2]
    return m[1], member, int(m[3]), int(m[4])


def accessors(field):
    name, slot = field.split(':')
    if slot == 'list':
        return [('uint32_t', name + '_first', 'n.c'),
                ('uint32_t', name + '_count', 'n.d')]
    if slot == 'vlist':
        return [('uint32_t', name + '_first',
                 'static_cast<uint32_t>(n.value)'),
                ('uint32_t', name + '_count',
                 'static_cast<uint32_t>(n.value >> 32)')]
    if bits(slot):
        prefix, member, shift, width = bits(slot)
        read = '((%s >> %d) & 0x%xu)' % (member, shift, (1 << width) - 1)
        if prefix == '?':
            return [('bool', name, read + ' != 0')]
        # (a slot's bits are a uint32_t already)
        if member in ('n.value', 'n.op'):
            read = 'static_cast<uint32_t>' + read
        return [('uint32_t', name, read)]
    if slot == 'op':
        return [('uint8_t', name, 'n.op')]
    if slot == 'value':
        return [('uint64_t', name, 'n.value')]
    if slot == 'type':
        return [('QualifiedType', name, 'QualifiedType{n.d}')]
    if slot[0] == '&':
        return [('EntityIndex', name, 'n.entity_%s()' % slot[1])]
    if slot[0] == '?':
        return [('bool', name, 'n.%s != 0' % slot[1:])]
    if slot[0] == '#':
        return [('uint32_t', name, 'n.%s' % slot[-1])]
    # (a b c d, or ~a .. ~d)
    return [('SemanticIndex', name, 'SemanticIndex(n.%s)' % slot[-1])]


def setters(field):
    name, slot = field.split(':')
    if slot == 'list':
        return [('set_%s' % name, 'uint32_t first, uint32_t count',
                 ['n.c = first;', 'n.d = count;'])]
    if slot == 'vlist':
        return [('set_%s' % name, 'uint32_t first, uint32_t count',
                 ['n.value = static_cast<uint64_t>(count) << 32 | first;'])]
    if bits(slot):
        prefix, member, shift, width = bits(slot)
        mask = (1 << width) - 1
        type_ = 'bool' if prefix == '?' else 'uint32_t'
        stored = {'n.value': 'uint64_t', 'n.op': 'uint8_t'}.get(member,
                                                               'uint32_t')
        # (no cast of a uint32_t to itself)
        value = 'v'
        if type_ == 'bool' or stored != 'uint32_t':
            value = 'static_cast<%s>(v)' % stored
        clear = '%uu' % (mask << shift)
        if stored != 'uint32_t':
            clear = 'static_cast<%s>(0x%xu) << %d' % (stored, mask, shift)
        merged = 'kept | (%s & 0x%xu) << %d' % (value, mask, shift)
        if stored != 'uint32_t':
            if stored == 'uint8_t':
                merged = 'static_cast<%s>(%s)' % (stored, merged)
        return [('set_%s' % name, '%s v' % type_, [
            '%s kept = %s & ~(%s);' % (stored, member, clear),
            '%s = %s;' % (member, merged)])]
    if slot == 'op':
        return [('set_%s' % name, 'uint8_t v', ['n.op = v;'])]
    if slot == 'value':
        return [('set_%s' % name, 'uint64_t v', ['n.value = v;'])]
    if slot == 'type':
        return [('set_%s' % name, 'QualifiedType v', ['n.d = v.bits;'])]
    if slot[0] == '&':
        return [('set_%s' % name, 'EntityIndex v',
                 ['n.set_entity_%s(v);' % slot[1]])]
    if slot[0] == '?':
        return [('set_%s' % name, 'bool v', ['n.%s = v;' % slot[1:]])]
    if slot[0] == '#':
        return [('set_%s' % name, 'uint32_t v', ['n.%s = v;' % slot[-1]])]
    return [('set_%s' % name, 'SemanticIndex v',
             ['n.%s = v.index();' % slot[-1]])]


def field_members(field):
    """a field as a member of the kind's SemanticFields: (type, name, store
    lines)"""
    name, slot = field.split(':')
    if slot in ('list', 'vlist'):
        # (a list in value holds entities, not nodes)
        items = {'list': 'NodeItems', 'vlist': 'EntityItems'}[slot]
        return (items, name, [
            'if (!%s.items.empty())' % name,
            '    e.set_%s(semantic_list(tree, %s.items), %s.items.size());'
            % (name, name, name)])
    setter, parameters, _ = setters(field)[0]
    type_ = parameters.rsplit(' ', 1)[0]
    if slot == 'op':
        return ('NodeOp', name, ['e.%s(%s.value);' % (setter, name)])
    return (type_, name, ['e.%s(%s);' % (setter, name)])


def has_op(fields):
    """whether a kind names its op byte, or a part of it, as a field"""
    return any(re.match(r'[#?]?op($|@)', f.split(':')[1]) for f in fields.split())


def child_mask(fields):
    mask = 0
    for field in fields.split():
        slot = field.split(':')[1]
        if len(slot) == 1:
            mask |= 1 << 'abcd'.index(slot)
    return mask


def list_place(fields):
    for field in fields.split():
        slot = field.split(':')[1]
        if slot in ('list', 'vlist'):
            return 1 if slot == 'list' else 2
    return 0


def generate():
    kinds = re.findall(r'^SEMANTIC_KIND\((\w+),', open(KINDS).read(), re.M)
    unknown = sorted(set(VIEWS) - set(kinds))
    if unknown:
        sys.exit('gen-semantic-views: no such kind: ' + ', '.join(unknown))
    out = ['/* Generated by src/tools/gen-semantic-views.py: do not edit. */', '']
    for kind in kinds:
        if kind not in VIEWS:
            continue
        out += ['template <> class SemanticView<SemanticNode::Kind::%s>' % kind,
                '{',
                '  public:',
                '    explicit SemanticView(const SemanticNode &node) : n(node)',
                '    {',
                '    }']
        for field in VIEWS[kind].split():
            for type_, name, expr in accessors(field):
                out += ['    %s %s() const' % (type_, name),
                        '    {',
                        '        return %s;' % expr,
                        '    }']
        out += ['', '  private:',
                '    [[maybe_unused]] const SemanticNode &n;',
                '};', '']
        out += ['template <> class SemanticEdit<SemanticNode::Kind::%s>' % kind,
                '{',
                '  public:',
                '    explicit SemanticEdit(SemanticNode &node) : n(node)',
                '    {',
                '    }']
        for field in VIEWS[kind].split():
            for name, parameters, body in setters(field):
                out += ['    void %s(%s) const' % (name, parameters), '    {']
                out += ['        ' + line for line in body]
                out += ['    }']
        if not has_op(VIEWS[kind]):
            out += ['    void set_op(uint8_t v) const', '    {', '        n.op = v;', '    }']
        out += ['', '  private:', '    [[maybe_unused]] SemanticNode &n;',
                '};', '']
    out += ['/* per kind with a view, the fields a builder sets by name:',
            '   make<node::K>(at, {.name = ...}) for a statement and',
            '   make<node::K>(m, at, {...}) for an expression (SemanticAnalysis); a braced',
            '   list in a NodeItems lives to the end of the full expression only,',
            '   so the fields are given in the call, not kept in a variable */']
    for kind in kinds:
        if kind not in VIEWS:
            continue
        members = list(map(field_members, VIEWS[kind].split()))
        if not has_op(VIEWS[kind]):
            members.append(('NodeOp', 'op', ['if (op.value)', '    e.set_op(op.value);']))
        out += ['template <> struct SemanticFields<SemanticNode::Kind::%s> {' % kind]
        for type_, name, _ in members:
            # (a scalar starts at 0; a class type starts empty by itself)
            init = '{}' if type_ in ('uint32_t', 'uint8_t', 'uint64_t', 'bool') else ''
            out.append('    %s %s%s;' % (type_, name, init))
        out += ['    void store([[maybe_unused]] SemanticEdit<SemanticNode::Kind::%s> e,' % kind,
                '               [[maybe_unused]] SemanticTree &tree) const',
                '    {']
        for _, _, lines in members:
            out += ['        ' + line for line in lines]
        out += ['    }', '};', '']
    out += ['/* the kinds by their names alone: make<node::Block>, get<node::Call> */',
            'namespace node {']
    for kind in kinds:
        out.append('inline constexpr SemanticNode::Kind %s = SemanticNode::Kind::%s;'
                   % (kind, kind))
    out += ['} // namespace node', '']
    out += ['/* per kind with a view: bit 0 to 3, its a to d is a child node */',
            'inline constexpr std::array<uint8_t, %d> semantic_child_mask = {' % len(kinds)]
    for kind in kinds:
        out.append('    %d, /* %s */' % (child_mask(VIEWS.get(kind, '')), kind))
    out += ['};', '']
    out += ['/* where a kind keeps its list: 0 none, 1 in c and d, 2 in value */',
            'inline constexpr std::array<uint8_t, %d> semantic_list_place = {' % len(kinds)]
    for kind in kinds:
        out.append('    %d, /* %s */' % (list_place(VIEWS.get(kind, '')), kind))
    out += ['};', '']
    return '\n'.join(out)


def main():
    text = generate()
    if '--check' in sys.argv[1:]:
        if not os.path.exists(OUT) or open(OUT).read() != text:
            sys.exit('gen-semantic-views: %s is not current' % OUT)
        return
    open(OUT, 'w').write(text)


if __name__ == '__main__':
    main()
