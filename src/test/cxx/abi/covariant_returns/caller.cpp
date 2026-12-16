/* abi-cxx-x86_64: covariant return thunks ([class.virtual]/8) across
   units: callers and callees share the vtable slots and the _ZTc thunks */
#include <stdio.h>
#include "shared.h"

/* a level made and called in this unit only */
struct Tool : Plugin {
    int tool = 7;
    Tool *self() override { return this; }
};

int main()
{
    CodeModule *m = make_module();
    CodeModule *p = make_plugin();
    printf("%d %d\n", use(m), use(p));
    printf("%d %d\n", m->self() == m, p->self() == p);
    Module *module = static_cast<Module *>(m);
    printf("%d %d %d\n", module->self()->module, module->reference().object,
           module->none() == nullptr);
    Plugin *plugin = static_cast<Plugin *>(p);
    printf("%d %d\n", plugin->self()->plugin, plugin->none() == nullptr);
    Module *as_module = plugin;
    printf("%d %d\n", as_module->self()->module,
           as_module->self() == as_module);
    Factory *f = make_maker();
    printf("%d\n", f->make()->code);
    printf("%d\n", static_cast<Maker *>(f)->make()->module);
    Tool tool;
    CodeModule *t = &tool;
    printf("%d %d %d\n", use(t), t->self() == t,
           static_cast<Plugin &>(tool).self()->extra);
    return 0;
}
