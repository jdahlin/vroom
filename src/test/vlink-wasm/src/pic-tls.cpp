extern thread_local int et; thread_local int dt = 3; static thread_local int st = 4; static int q; thread_local int *pt = &q; __attribute__((visibility("hidden"))) thread_local int hd = 5;
int a(){ return et; } int d(){return dt;} int s(){return ++st + *pt + hd;}
struct S{ virtual int f(); int x; virtual ~S(); }; int S::f(){return x;} S*mk(){return new S;}
void g(); int c(){ try { g(); } catch(int e){return e;} catch(S&s){return s.x;} return 0; } void th(){ throw S(); }
