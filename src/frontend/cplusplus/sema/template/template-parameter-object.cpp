/*
 * template-parameter-object.cpp: non-type template-parameters of class type:
 * which classes are structural ([temp.param]/7), the argument converted to
 * the parameter's type and evaluated ([temp.arg.nontype]/2), and the
 * template parameter object of that value ([temp.param]/8): one variable per
 * type and value, so equivalent arguments ([temp.type]/2) are the same
 * argument.  Its initializer is rebuilt from the value in one canonical form,
 * which constant evaluation, lowering and mangling all read.
 */
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"
#include "frontend/cplusplus/sema/class.h"

namespace cplusplus
{

/*
 * [temp.param]/7: "a literal class type with the following properties: all
 * base classes and non-static data members are public and non-mutable and
 * the types of all bases classes and non-static data members are structural
 * types or (possibly multi-dimensional) array thereof."  False also for what
 * has no rules here: a polymorphic class, a virtual base, a destructor.
 */
bool SemanticAnalysis::structural_class(EntityIndex c) const
{
    if (!require_complete(c))
        return false;
    const Entity &k = entity_table[c];
    sema::Class cls = class_of(c);
    if (!cls.defined() || cls.is_dynamic() || cls.has_virtual_bases() ||
        cls.destructor() || literal_type(k.type) == Constness::NotConstant)
        return false;
    for (EntityIndex base_index : bases_of(k)) {
        const Entity &b = entity_table[base_index];
        if (b.access != Access::Public || !structural_member_type(b.type))
            return false;
    }
    for (EntityIndex member : members_of(k)) {
        const Entity &m = entity_table[member];
        if (m.base_subobject)
            continue;
        if (m.access != Access::Public || m.mutable_member ||
            !structural_member_type(m.type))
            return false;
    }
    return true;
}

bool SemanticAnalysis::structural_member_type(QualifiedType t) const
{
    while (type_table[t.unqualified()].kind == Type::Kind::Array)
        t = type_table[t.unqualified()].operand;
    if (type_table[t.unqualified()].kind == Type::Kind::ClassType)
        return structural_class(type_table[t.unqualified()].entity);
    /* (a scalar type is structural: a floating member too, though a
       floating parameter has no rules yet) */
    return is_floating(t) || structural_parameter_type(t);
}

/* the template parameter object of type that written, one name, denotes:
   0 where it is something else */
EntityIndex SemanticAnalysis::named_parameter_object(SyntaxElement written,
                                                     QualifiedType type)
{
    TokenIndex first{}, end{};
    if (written.is_token()) {
        first = written.token();
        end = first + 1;
    } else {
        first = written.first_token();
        end = tree[written.index()].end_token;
    }
    if (end != first + 1 || tokens[first].kind != TokenKind::Identifier)
        return 0;
    EntityIndex e =
        lookup_unqualified(tokens.identifier(first), LookupFilter::Any).entity;
    if (e && entity_table[e].details().template_parameter_object &&
        entity_table[e].type.unqualified() == type.unqualified())
        return e;
    return 0;
}

/*
 * [temp.arg.nontype]/2: "A template-argument for a non-type
 * template-parameter shall be a converted constant expression of the type of
 * the template-parameter": written copy-initializes an object of type to,
 * which is evaluated, and the argument is the template parameter object of
 * its value.
 */
AnalysisResult SemanticAnalysis::class_argument(SyntaxRef at, QualifiedType to,
                                                SyntaxElement written,
                                                TemplateArgument &out)
{
    QualifiedType type = QualifiedType::make(to.unqualified(), cv_none);
    if (!structural_class(type_table[type.unqualified()].entity))
        return not_supported_because(
            at, "temp.param",
            "a parameter of a class type that is not structural");
    /* [temp.arg.nontype]: an argument that names a template parameter
       object of the type is that object, not copied again [impl.clang] */
    if (EntityIndex named = named_parameter_object(written, type)) {
        out.kind = TemplateArgument::KindT::Value;
        out.type = type;
        out.value = named.index();
        return AnalysisResult::WellFormed;
    }
    InitializedValue value;
    VTRY(r, initialize_from(at, written, type, InitForm::Copy, value));
    if (!value.node)
        return not_supported_because(
            at, "temp.arg.nontype",
            "a class argument whose initialization is not kept");
    ConstantEvaluation state;
    Constness c = evaluate_object_initializer(state, type, value.node);
    if (c == Constness::NotConstant)
        return ill_formed(at,
                          "a template argument shall be a converted constant "
                          "expression of the type of the parameter",
                          "temp.arg.nontype");
    if (c != Constness::Constant || state.heap_live)
        return not_supported_because(
            at, "temp.arg.nontype",
            "a class argument the evaluator cannot evaluate");
    const ConstantValue result = state.objects[0].value;
    TokenIndex token = written.first_token();
    if (written.is_token())
        token = written.token();
    SemanticIndex node = {};
    {
        /* (the object is needed by every use of the specialization) */
        ScopedValue<uint32_t> evaluated(unevaluated, 0);
        node = parameter_object_node(state, type, result, token);
    }
    if (!node)
        return not_supported_because(
            at, "temp.arg.nontype",
            "a class argument with a subobject value of an unhandled kind");
    EntityIndex object = template_parameter_object(type, node);
    out.kind = TemplateArgument::KindT::Value;
    out.type = type;
    out.value = object.index();
    return r;
}

/* the canonical initializer of a subobject of type type with the value v:
   0 for a value with no rules here */
SemanticIndex
SemanticAnalysis::parameter_object_node(const ConstantEvaluation &state,
                                        QualifiedType type,
                                        const ConstantValue &v, TokenIndex at)
{
    const struct Type record = type_table[type.unqualified()];
    ExpressionMeaning m;
    m.type = QualifiedType::make(type.unqualified(), cv_none);
    m.evaluation = Constness::Constant;
    if (record.kind == Type::Kind::ClassType ||
        record.kind == Type::Kind::Array) {
        OwnedArray<SemanticIndex> items;
        EntityIndex active = {};
        if (record.kind == Type::Kind::Array) {
            if (v.kind != ConstantValue::Kind::Array)
                return {};
            for (const auto &element : state.elements.run(v.first, v.count)) {
                SemanticIndex item =
                    parameter_object_node(state, record.operand, element, at);
                if (!item)
                    return {};
                items.append(item);
            }
        } else if (v.kind == ConstantValue::Kind::UnionObject) {
            active = v.member;
            if (active) {
                SemanticIndex item =
                    parameter_object_node(state, entity_table[active].type,
                                          state.elements[v.first], at);
                if (!item)
                    return {};
                items.append(item);
            }
        } else if (v.kind == ConstantValue::Kind::ClassObject) {
            EntityIndex c = record.entity;
            for (auto [i, element] :
                 enumerate(state.elements.run(v.first, v.count))) {
                EntityIndex member =
                    class_members[entity_table[c].first_member + i];
                if (!initializer_member(member))
                    continue;
                QualifiedType member_type = entity_table[member].type;
                SemanticIndex item =
                    parameter_object_node(state, member_type, element, at);
                if (!item)
                    return {};
                items.append(item);
            }
        } else
            return {};
        SemanticIndex node = expression_node(
            SemanticNode::Kind::InitializerList, m, at, active.index());
        semantics.set_list(node, {items.data(), items.size()});
        return node;
    }
    if (record.kind == Type::Kind::PointerToMember) {
        if (v.kind != ConstantValue::Kind::MemberPointer)
            return {};
        if (v.designator)
            return expression_node(SemanticNode::Kind::MemberPointer, m, at,
                                   v.designator.index());
        return expression_node(SemanticNode::Kind::Constant, m, at);
    }
    if (record.kind == Type::Kind::Pointer) {
        if (v.kind != ConstantValue::Kind::Pointer || v.extent || v.literal)
            return {};
        EntityIndex target = v.designator;
        if (v.count) {
            if (v.first & element_place)
                return {};
            target = state.objects[v.first].entity;
            if (!target)
                return {};
        }
        if (!target)
            return expression_node(SemanticNode::Kind::Constant, m, at);
        /* /3: not "the result of a typeid expression" */
        if (v.offset || entity_table[target].automatic ||
            entity_table[target].details().typeinfo_of ||
            !(record.operand.unqualified() ==
              entity_table[target].type.unqualified()))
            return {};
        ExpressionMeaning object;
        object.type = entity_table[target].type;
        object.category = ValueCategory::Lvalue;
        object.evaluation = Constness::Constant;
        object.node = expression_node(SemanticNode::Kind::Entity, object, at,
                                      target.index());
        address_of_glvalue(at, object);
        return object.node;
    }
    FundamentalType f = evaluated_type(type);
    if (f == FundamentalType::None ||
        (v.kind != ConstantValue::Kind::Integer &&
         v.kind != ConstantValue::Kind::Floating) ||
        !value_kept_exactly(type, v))
        return {};
    m.value = kept_of(f, v);
    return expression_node(SemanticNode::Kind::Constant, m, at);
}

/* [temp.type]/2: whether two canonical initializers of one type give
   template-argument-equivalent values */
bool SemanticAnalysis::equivalent_object_values(SemanticIndex a,
                                                SemanticIndex b) const
{
    const SemanticNode &x = semantics[a];
    const SemanticNode &y = semantics[b];
    if (x.kind != y.kind)
        return false;
    switch (x.kind) {
    case SemanticNode::Kind::InitializerList: {
        auto initializer_list_node =
            x.as<SemanticNode::Kind::InitializerList>();
        if (initializer_list_node.union_member() !=
                y.as<SemanticNode::Kind::InitializerList>().union_member() ||
            initializer_list_node.elements_count() !=
                y.as<SemanticNode::Kind::InitializerList>().elements_count())
            return false;
        NodeList left = semantics.nodes(initializer_list_node.elements_first());
        NodeList right = semantics.nodes(
            y.as<SemanticNode::Kind::InitializerList>().elements_first());
        for (uint32_t i = 0; i < initializer_list_node.elements_count(); i++)
            if (!equivalent_object_values(left[i], right[i]))
                return false;
        return true;
    }
    case SemanticNode::Kind::Address:
        return equivalent_object_values(
            x.as<SemanticNode::Kind::Address>().operand(),
            y.as<SemanticNode::Kind::Address>().operand());
    case SemanticNode::Kind::Entity:
    case SemanticNode::Kind::MemberPointer:
        return x.entity_a() == y.entity_a();
    default:
        return x.value == y.value;
    }
}

/* [temp.param]/8: "All such template parameters in the program of the same
   type with the same value denote the same template parameter object" */
EntityIndex SemanticAnalysis::template_parameter_object(QualifiedType type,
                                                        SemanticIndex node)
{
    QualifiedType constant = QualifiedType::make(type.unqualified(), cv_const);
    for (EntityIndex e : parameter_objects)
        if (entity_table[e].type == constant &&
            equivalent_object_values(entity_table[e].definition, node))
            return e;
    EntityIndex e = entity_table.make(Entity::Kind::Variable, 0, {});
    Entity &x = entity_table[e];
    x.type = constant;
    x.constexpr_ = true;
    x.defined = true;
    x.definition = node;
    x.linkage_of_name = Entity::Linkage::External;
    if (type_without_external_linkage(type, true, true) ||
        names_internal_object(node))
        x.linkage_of_name = Entity::Linkage::Internal;
    entity_table.edit(x).template_parameter_object = true;
    parameter_objects.append(e);
    return e;
}

/* [basic.link]/4: whether a value names an object or function no other
   translation unit can name */
bool SemanticAnalysis::names_internal_object(SemanticIndex node) const
{
    const SemanticNode &x = semantics[node];
    if (x.kind == SemanticNode::Kind::InitializerList) {
        NodeList items = semantics.nodes(
            x.as<SemanticNode::Kind::InitializerList>().elements_first());
        for (uint32_t i = 0;
             i < x.as<SemanticNode::Kind::InitializerList>().elements_count();
             i++)
            if (names_internal_object(items[i]))
                return true;
        return false;
    }
    if (x.kind == SemanticNode::Kind::Address)
        return names_internal_object(
            x.as<SemanticNode::Kind::Address>().operand());
    if (x.kind != SemanticNode::Kind::Entity &&
        x.kind != SemanticNode::Kind::MemberPointer)
        return false;
    EntityIndex named = x.entity_a();
    return entity_table[named].linkage_of_name == Entity::Linkage::Internal ||
           unit_local(named);
}

/* whether the integer or enumeration type t is signed */
bool SemanticAnalysis::signed_literal(QualifiedType t) const
{
    FundamentalType f = evaluated_type(t);
    return f != FundamentalType::None &&
           fundamental_type_is_signed(tokens.files.behavior, f);
}

/* whether the i-th argument of the specialization e (the element'th of a
   pack) is a template parameter object, object */
bool SemanticAnalysis::specialization_parameter_object(EntityIndex e,
                                                       uint32_t i,
                                                       EntityIndex &object,
                                                       uint32_t element) const
{
    const TemplateArgument &a = specialization_template_argument(e, i, element);
    object = {};
    if (a.kind != TemplateArgument::KindT::Value || a.template_entity ||
        !a.value ||
        type_table[a.type.unqualified()].kind != Type::Kind::ClassType)
        return false;
    object = entity_index_in(a.value);
    return true;
}

} // namespace cplusplus
