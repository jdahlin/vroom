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
  ?b ?op      a bool kept in that slot
  &a &b       an entity
  op          the op byte
  value       the 64-bit value
  first       a node kept in first, of a kind with no list
  type        the computation type
  list        first and count: name_first(), name_count()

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
    'Assignment': 'left:a right:b initializes:?c member_store:?d computation:type',
    'Conditional': 'condition:a when_true:b when_false:c omitted_operand:d',
    'Comma': 'left:a right:b',
    'Call': 'callee:a object:b virtual_call:?c right_first:?d arguments:list',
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
    'NewObject': 'allocation:a initialization:b may_return_null:?c element_count:d cookie:value deallocation:first',
    'Allocated': '',
    'ArrayCount': '',
    'ArraySize': 'elements:a element_size:value cookie:#d',
    'ArrayIndex': '',
    'DeleteObject': 'operand:a destruction:b deallocation:c cookie:#d virtual_destructor:value allocated:type',
    'ThrowException': 'initialization:a thrown:type',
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
    'GnuAsmStatement': 'operands:list outputs:#a clobbers_first:#b clobbers_count:#c labels_first:#d flags:value',
    'TryStatement': 'block:a handlers:list',
    'Handler': 'declaration:a block:c caught:type',
    'AssumeStatement': 'condition:a',
    'NullStatement': '',
    'ConditionDeclaration': 'declaration:a condition:b',
    'FunctionBody': 'block:a member_initializers:b destructions:c handlers:d parameters:list',
}


def accessors(field):
    name, slot = field.split(':')
    if slot == 'list':
        return [('uint32_t', name + '_first', 'n.first'),
                ('uint32_t', name + '_count', 'n.count')]
    if slot == 'op':
        return [('uint8_t', name, 'n.op')]
    if slot == 'value':
        return [('uint64_t', name, 'n.value')]
    if slot == 'first':
        return [('uint32_t', name, 'n.first')]
    if slot == 'type':
        return [('QualifiedType', name, 'n.computation')]
    if slot[0] == '&':
        return [('EntityIndex', name, 'n.entity_%s()' % slot[1])]
    if slot[0] == '?':
        return [('bool', name, 'n.%s != 0' % slot[1:])]
    return [('uint32_t', name, 'n.%s' % slot[-1])]


def setters(field):
    name, slot = field.split(':')
    if slot == 'list':
        return [('set_%s' % name, 'uint32_t first, uint32_t count',
                 ['n.first = first;', 'n.count = count;'])]
    if slot == 'op':
        return [('set_%s' % name, 'uint8_t v', ['n.op = v;'])]
    if slot == 'value':
        return [('set_%s' % name, 'uint64_t v', ['n.value = v;'])]
    if slot == 'type':
        return [('set_%s' % name, 'QualifiedType v', ['n.computation = v;'])]
    if slot == 'first':
        return [('set_%s' % name, 'uint32_t v', ['n.first = v;'])]
    if slot[0] == '&':
        return [('set_%s' % name, 'EntityIndex v',
                 ['n.set_entity_%s(v);' % slot[1]])]
    if slot[0] == '?':
        return [('set_%s' % name, 'bool v', ['n.%s = v;' % slot[1:]])]
    return [('set_%s' % name, 'uint32_t v', ['n.%s = v;' % slot[-1]])]


def child_mask(fields):
    mask = 0
    for field in fields.split():
        slot = field.split(':')[1]
        if len(slot) == 1:
            mask |= 1 << 'abcd'.index(slot)
    return mask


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
        out += ['', '  private:', '    [[maybe_unused]] SemanticNode &n;',
                '};', '']
    out += ['/* per kind with a view: bit 0 to 3, its a to d is a child node */',
            'inline constexpr std::array<uint8_t, %d> semantic_child_mask = {' % len(kinds)]
    for kind in kinds:
        out.append('    %d, /* %s */' % (child_mask(VIEWS.get(kind, '')), kind))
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
