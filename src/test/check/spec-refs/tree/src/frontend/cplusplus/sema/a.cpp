/* [expr.add]/2 the operands shall be arithmetic, [expr.add]/9 [nope.x]/1 [expr.add]/3
 * [abi:mangle.name] and [abi:nope]
 *   <name> ::= <nested-name>
 *          ::= <local-name>
 *          ::= <unknown-name>
 * [abi:mangle.type]
 *   <name> ::= <nested-name>
 *   <type> ::= v
 *
 * "ill-formed if the type is void" /3 and "shall be initialized only once" [dcl.init]/1
 * [ext:gnu_x] [ext:bogus]
 *     additive-expression:
 *         multiplicative-expression
 *         additive-expression '+' multiplicative-expression
 *         additive-expression '*' multiplicative-expression
 *         '+' '+' multiplicative-expression
 *     bogus-thing:
 *         x
 *     selection-statement:
 *         'if' constexpr_opt '(' condition ')' statement
 *         ...
 *     sign: one of
 *         + - * /
 *     sign: one of
 *         + - * %
 */
int f();
