// [basic.scope.namespace]/2: what an import does not make visible (clang refuses the same lines)
import outer;
int a = visible();
int b = module_only();
int c = internal();
int d = reachable().n;
Hidden e;
Global f;
int g = global_function(with_global());
int h = from_inner();
int i = N::exported + N::unexported;
int j = Closed::one;
int k = call(reachable());
int visible(int);
int visible();
struct Hidden { char c; };
