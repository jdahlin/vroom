/*
 * The kinds of semantic tree node (semantic_node), each with what its
 * fields hold.
 *
 * SEMANTIC_KIND(name)
 */
SEMANTIC_KIND(None, "none")
/* ---- expressions ---- */
/* a prvalue whose value analysis knows (a literal, sizeof, a folded
   operation): value, as expression_meaning keeps it */
SEMANTIC_KIND(Constant, "constant")
/* at: the string-literal; an lvalue of array type */
SEMANTIC_KIND(StringLiteral, "string_literal")
/* a: the variable or function named; a reference variable names the
   object or function it refers to.  op 1: an inheriting constructor's
   parameter handed on as the inherited constructor's parameter object
   itself ([class.inhctor.init]/1), or a closure's __invoke's as the
   call operator's */
SEMANTIC_KIND(Entity, "entity")
/* op: a conversion_kind; a: the operand */
SEMANTIC_KIND(Conversion, "conversion")
/* [ext:gnu_vector_size] __builtin_shufflevector: a, b: the two vectors;
   the list: the constant lane indices (-1 any) */
SEMANTIC_KIND(VectorShuffle, "vector_shuffle")
/* [ext:gnu_complex] __builtin_complex(a, b): a, b real and imaginary parts */
SEMANTIC_KIND(ComplexValue, "complex_value")
/* [ext:gnu_complex] op: 0 real (__real__ / creal), 1 imag (__imag__ / cimag),
   2 conj (__builtin_conj); a: complex operand */
SEMANTIC_KIND(ComplexPart, "complex_part")
/* [ext:gnu_compound_literals] (T){...}: a: the initializer list; an object
   of the type that lives to the end of the enclosing block */
SEMANTIC_KIND(CompoundLiteral, "compound_literal")
/* op: the operator (+ - ~ !); a */
SEMANTIC_KIND(Unary, "unary")
/* &a, *a */
SEMANTIC_KIND(Address, "address")
SEMANTIC_KIND(Indirection, "indirection")
/* op: an increment_kind; a: the lvalue */
SEMANTIC_KIND(Increment, "increment")
/* op: the operator; a, b: the converted operands (pointer arithmetic
   too) */
SEMANTIC_KIND(Binary, "binary")
SEMANTIC_KIND(LogicalAnd, "logical_and")
SEMANTIC_KIND(LogicalOr, "logical_or")
/* op: = or the compound operator; a: the lvalue, b: the converted
   right operand; a compound assignment's computation type is
   computation; d: 1 for a member's store of its initialization
   (subobject_store), c: 1 when that store initializes (a zero) */
SEMANTIC_KIND(Assignment, "assignment")
/* a ? b : c; a glvalue when b and c are.  [ext:gnu_conditional_omitted]
   a ? : c has no b: a is the condition converted to bool, d the value
   of the first operand converted as the second operand would be (the
   same operand node a converts, evaluated once: lowering uses d alone) */
SEMANTIC_KIND(Conditional, "conditional")
/* a, b */
SEMANTIC_KIND(Comma, "comma")
/* a: the function lvalue or pointer prvalue; the arguments, each
   initialized as its parameter, are list[first .. first + count); b:
   for a non-static member function, the object's address, its
   implicit object argument ([over.match.funcs]/4: `this`), else 0;
   c: 1 for a virtual call ([class.virtual]/16: the final overrider in
   the object's dynamic type, through its virtual table); d: 1 for an
   assignment operator's call in operator notation, whose right operand
   is evaluated before the left ([expr.ass]/1, [over.match.oper]/2) */
SEMANTIC_KIND(Call, "call")
/* a: the pointer prvalue, b: the integer prvalue (E1[E2] with the
   operands in that order) */
SEMANTIC_KIND(Subscript, "subscript")
/* [expr.ref]: a: the object (a glvalue of class type), b: the
   non-static data member; an lvalue if the object is one; c: the class
   the member is named through (0: none) */
SEMANTIC_KIND(Member, "member")
/* [expr.ref]/6.3.2: a: the object's address (a prvalue), b: the
   non-static member function; only the postfix-expression of a call */
SEMANTIC_KIND(BoundMemberFunction, "bound_member_function")
/* [expr.unary.op]/3.1: &C::m, a prvalue of type "pointer to member of
   class C": a: the non-static member m (a data member or a member
   function) */
SEMANTIC_KIND(MemberPointer, "member_pointer")
/* [expr.mptr.oper]: E1.*E2 and E1->*E2: a: the address of the object
   (a prvalue of type pointer to the member pointer's class), b: the
   pointer to member (a prvalue).  To a data member, an lvalue (or an
   xvalue) of its type; to a member function, a prvalue of function
   type, only the postfix-expression of a call ([expr.mptr.oper]/6) */
SEMANTIC_KIND(MemberPointerAccess, "member_pointer_access")
/* ---- initializers ---- */
/* value- or zero-initialization: a scalar's 0, an array's all zero */
SEMANTIC_KIND(Zero, "zero")
/* an array's elements, each initialized, in list[first .. first +
   count); the rest zero.  A union's: a: the member initialized */
SEMANTIC_KIND(InitializerList, "initializer_list")
/* [dcl.init.aggr]/5.1: an element initialized from its default member
   initializer that names members: a: the initializer, b: the `this` it
   was analysed with, which the evaluator binds to the aggregate */
SEMANTIC_KIND(DefaultMemberInitializer, "default_member_initializer")
/* a: the glvalue a reference binds to; a prvalue: a temporary
   materialized from it ([conv.rval]) */
SEMANTIC_KIND(BindReference, "bind_reference")
/* [class.ctor]/2: a constructor called: a: the object it initializes
   (a glvalue; 0 for the object the initializer is of, a declared
   variable, or a temporary when the node is used as a prvalue), b: the
   constructor, its arguments (each initialized as its parameter) in
   list[first .. first + count) */
SEMANTIC_KIND(Construct, "construct")
/* [class.dtor]/13: a destructor called: a: the object (a glvalue), b:
   the destructor */
SEMANTIC_KIND(Destroy, "destroy")
/* [expr.new]: a: the allocation function's call (a void* prvalue), b:
   the object's initialization (0: none), a construct node whose
   object is the allocated node's, or the value stored in it; c: 1 when
   the allocation function may return a null pointer, which the
   initialization is skipped for ([expr.new]/20); d: for an array of
   a class with a constructor or destructor, the element count (a
   std::size_t prvalue, evaluated once), b then each element's
   initialization (its object *allocated, the element), value the
   size of the array cookie before the elements ([abi:array-cookies]:
   0 for none) */
SEMANTIC_KIND(NewObject, "new_object")
/* the pointer (a prvalue of type) the enclosing new_object's
   allocation returned, or the enclosing delete_object's operand (in
   an array's construction or destruction, the element's) */
SEMANTIC_KIND(Allocated, "allocated")
/* the element count (a std::size_t prvalue) the enclosing new_object
   or delete_object holds (new_object's d; the array cookie's) */
SEMANTIC_KIND(ArrayCount, "array_count")
/* [expr.new]/9, /15: an array's size in bytes, its count a times the
   element's size value plus d, the array cookie's size; the size no
   allocation can give (all ones) when that does not fit in
   std::size_t */
SEMANTIC_KIND(ArraySize, "array_size")
/* the index (a long prvalue) of the element the innermost enclosing
   array_loop is at */
SEMANTIC_KIND(ArrayIndex, "array_index")
/* [expr.delete]: a: the operand (a pointer prvalue), b: the
   destructor's call on *allocated (0: none), c: the deallocation
   function's call; nothing when the operand is a null pointer.
   computation: the type of the allocated node, the operand's without
   the pointee's cv-qualifiers ([expr.delete]/11).  value: 1 when the
   deleting destructor is called through the virtual table instead of
   b and c; 2 (::delete) when the complete object destructor is
   called through the virtual table, then c is given the most derived
   object's address (the offset to top added); d: for an array with a cookie, its size: b is each
   element's destruction (last first), c is given the cookie's address
   as allocated and array_count is the cookie's count */
SEMANTIC_KIND(DeleteObject, "delete_object")
/* [expr.throw]: a: the initialization of the exception object ([except.throw]/3: copy-initialized from
   the operand), of *allocated, a pointer to the memory the lowering makes (0: none, a rethrow);
   computation: the exception object's type */
SEMANTIC_KIND(ThrowException, "throw_exception")
/* [expr.await]: a: the awaiter (the operand, or what its operator co_await returned), b: the call of
   its await_resume, the expression's value.  A suspend point: lowering has no coroutines yet and
   refuses a function with one */
/* [expr.await]/3: declaration: the awaiter's variable; ready: its
   await_ready() call, suspend: its await_suspend(handle), resume: its
   await_resume(), the value */
SEMANTIC_KIND(Await, "await_")
/* [dcl.fct.def.coroutine]/5: the promise object of the coroutine being defined, an lvalue of the
   node's type (the class std::coroutine_traits<...>::promise_type names) */
SEMANTIC_KIND(CoroutinePromise, "coroutine_promise")
/* [expr.await]/3.5: the handle to the current coroutine, a prvalue of the
   std::coroutine_handle<P> type of the node whose one pointer is the
   frame's address */
SEMANTIC_KIND(CoroutineHandle, "coroutine_handle")
/* [except.handle]/10: an lvalue of the handler's exception object, of the node's type: what a
   handler's variable is initialized from */
SEMANTIC_KIND(ExceptionObject, "exception_object")
/* [ext:gnu_va_arg] __builtin_va_arg (a, T): a: the va_list (an
   lvalue); a prvalue of the node's type */
SEMANTIC_KIND(VaArg, "va_arg_")
/* [ext:gnu_labels_as_values] &&label: value: the label's identifier
   number; a prvalue of type void*, the address of the label in the
   function ([stmt.label]) */
SEMANTIC_KIND(LabelAddress, "label_address")
/* [ext:gnu_asm_statements] one operand of an asm statement (the value
   of its expression is no result): a: the expression (an lvalue for an
   output; an input is a prvalue, or an lvalue of an object the asm may
   take in memory), at: the constraint's string-literal token, b: the
   symbolic name's identifier token (0: none), value: 1 for an output */
SEMANTIC_KIND(GnuAsmOperand, "gnu_asm_operand")
/* [ext:clang_source_location] __builtin_FILE() and the like: op: a
   source_location_builtin; at: where it is written; b: the function it
   is written in (0: none); a prvalue of type unsigned int or const
   char*.  Inside a default_argument it is the call's */
SEMANTIC_KIND(SourceLocation, "SourceLocation")
/* [dcl.fct.def.general]/8 __func__, and [ext:clang_predefined_names]'s
   __FUNCTION__ and __PRETTY_FUNCTION__: op: a PredefinedNameForm; b:
   the function it is written in (0: none); an lvalue of type const
   char[N], the function's name as a string constant.  With op
   raw_literal, [lex.ext]/3's str of a raw literal operator call: the
   user-defined literal at `at` without its ud-suffix */
SEMANTIC_KIND(PredefinedName, "predefined_name")
/* [dcl.fct.default]/5: a default argument whose value depends on the
   call that uses it (source_location nodes inside): a: the argument's
   initialization; at: the call (the constructor of a default member
   initializer), b: the function the call is in (0: none) */
SEMANTIC_KIND(DefaultArgument, "default_argument")
/* [class.cdtor]/4, [abi:vtable-ctor]: a: the address of the object
   under construction or destruction (this), b: its class, whose
   virtual table pointer is stored in it */
SEMANTIC_KIND(VtablePointerStore, "vtable_pointer_store")
/* [ext:clang_vla] sizeof of a variable length array: a size_t prvalue,
   the bytes of the array of the type computation, read at run time
   (the bound was evaluated where the array was declared) */
SEMANTIC_KIND(VariableSize, "variable_size")
/* ---- statements ---- */
/* the statements in list[first .. first + count) */
SEMANTIC_KIND(Block, "block")
/* a: the expression; c: 1 when a discarded prvalue is materialized
   ([expr.context]/2); d: the one object kind of a constructor's or
   destructor's it is part of ([class.base.init]/7: a virtual base's,
   complete_object_only), else 0 */
SEMANTIC_KIND(ExpressionStatement, "expression_statement")
/* a: the variable declared, b: its initializer (0: none) */
SEMANTIC_KIND(DeclarationStatement, "declaration_statement")
/* a declaration of several variables: their declaration_statements in
   list[first .. first + count), in the enclosing block's scope */
SEMANTIC_KIND(Declarations, "declarations")
/* a: the condition (bool), b: the substatement, c: the else (0: none),
   d: the init-statement (0: none).  op 1: the condition, an expression
   (not a declaration), evaluates to the constant value (0 or 1), which
   code generation selects the substatement by ([impl.clang]) */
SEMANTIC_KIND(IfStatement, "if_statement")
/* a: the condition, b: the substatement */
SEMANTIC_KIND(WhileStatement, "while_statement")
/* a: the substatement, b: the condition */
SEMANTIC_KIND(DoStatement, "do_statement")
/* a: the init-statement (0: none), b: the condition (0: none), c: the
   expression (0: none), d: the substatement */
SEMANTIC_KIND(ForStatement, "for_statement")
/* an array's elements, each in turn: a: the statement run for each
   index (array_index) from 0 to value - 1, or from value - 1 down to 0
   when b is 1; no source code's loop: the implicit special members'
   work on an array member ([class.base.init]/9, [class.copy.ctor]/14,
   [class.dtor]/13) */
SEMANTIC_KIND(ArrayLoop, "array_loop")
/* a: the condition (promoted), b: the substatement, c: its value, a
   constant node, where it evaluates to a constant (0: not), which code
   generation switches on instead ([impl.clang]), d: the
   init-statement */
SEMANTIC_KIND(SwitchStatement, "switch_statement")
/* value: the case's converted value; a: the statement; b: the constant
   node of a GNU case range's upper bound (0:
   none) */
SEMANTIC_KIND(CaseLabel, "case_label")
SEMANTIC_KIND(StatementExpression, "statement_expression")
/* [ext:clang_blocks] a block literal, a block pointer prvalue: a: the
   closure object its captures initialize (a closure whose call operator is
   the block's body) */
SEMANTIC_KIND(BlockLiteral, "block_literal")
/* a: the statement */
SEMANTIC_KIND(DefaultLabel, "default_label")
/* value: the identifier's number; a: the statement */
SEMANTIC_KIND(IdentifierLabel, "identifier_label")
/* value: the identifier's number */
SEMANTIC_KIND(GotoStatement, "goto_statement")
/* [ext:gnu_labels_as_values] goto *a;: a: the address (a const void*
   prvalue) of a label whose address was taken in the function */
SEMANTIC_KIND(IndirectGotoStatement, "indirect_goto_statement")
SEMANTIC_KIND(BreakStatement, "break_statement")
SEMANTIC_KIND(ContinueStatement, "continue_statement")
/* a: the operand, initialized as the result (0: none) */
SEMANTIC_KIND(ReturnStatement, "return_statement")
/* [ext:gnu_asm_statements] asm (...): at: the template's
   string-literal token; list[first .. first + count): the outputs then
   the inputs, gnu_asm_operand nodes; a: how many are outputs; b, c:
   the clobbers' string-literal tokens, list[b .. b + c); d: the labels'
   identifier numbers of asm goto, list[d .. d + value >> 8); value & 1: volatile, & 2:
   inline, & 4: goto, & 8: extended (a colon) */
SEMANTIC_KIND(GnuAsmStatement, "gnu_asm_statement")
/* [except.pre]: a: the compound-statement (0: a function-try-block's, which is the function_body's
   a); the handlers (handler nodes) in list[first .. first + count) */
SEMANTIC_KIND(TryStatement, "try_statement")
/* [except.handle]: a: the declaration_statement of the exception-declaration's variable, initialized
   from the exception_object (0: catch (...) or an unnamed declaration), c: the compound-statement; computation: the
   type the handler matches ([except.handle]/3: the declared type without a reference and top-level
   cv, an array or function adjusted to a pointer) */
SEMANTIC_KIND(Handler, "handler")
/* [ext:clang_later_edition_features] (C++23's dcl.attr.assume)
   [[assume(expression)]];: a: the expression contextually converted to
   bool; not evaluated by code, a false value in a constant evaluation is
   not constant (dcl.attr.assume/2) */
SEMANTIC_KIND(AssumeStatement, "assume_statement")
/* [stmt.return.coroutine]/2: expression: the promise's return_void() or
   return_value(e) call; then the scope's variables are destroyed and the
   coroutine goes to its final suspend point */
SEMANTIC_KIND(CoroutineReturn, "coroutine_return")
/* ; */
SEMANTIC_KIND(NullStatement, "null_statement")
/* a condition that declares: a: the declaration_statement, b: its
   variable's value converted as the condition ([stmt.pre]/6, /7) */
SEMANTIC_KIND(ConditionDeclaration, "condition_declaration")
/* a function definition: a: the outermost block; the parameters'
   entities (0 for an unnamed one) are list[first .. first + count),
   a non-static member function's `this` first (an unnamed variable of
   pointer type, [class.this]/1); b: a constructor's member
   initializations ([class.base.init]), a block of expression
   statements, run before a (0: none); c: a destructor's destruction
   of its members and bases ([class.dtor]/13), a block run after a
   (0: none); evaluation not_constant when the body's analysis was not
   well-formed (a tree in part, which the evaluator does not run);
   d: a function-try-block's handlers ([except.pre]/1), a try_statement
   whose a is 0 (0: none) */
SEMANTIC_KIND(FunctionBody, "function_body")
