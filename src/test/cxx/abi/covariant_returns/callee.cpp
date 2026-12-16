#include "shared.h"

CodeModule *CodeModule::self()
{
    return this;
}

CodeModule &CodeModule::reference()
{
    return *this;
}

CodeModule *CodeModule::none()
{
    return this;
}

Module *Module::self()
{
    return this;
}

Module &Module::reference()
{
    return *this;
}

Module *Module::none()
{
    return nullptr;
}

Plugin *Plugin::self()
{
    return this;
}

Plugin *Plugin::none()
{
    return nullptr;
}

CodeModule *Factory::make()
{
    return nullptr;
}

Module *Maker::make()
{
    return &product;
}

CodeModule *make_module()
{
    return new Module;
}

CodeModule *make_plugin()
{
    return new Plugin;
}

Factory *make_maker()
{
    return new Maker;
}

int use(CodeModule *m)
{
    return m->self()->code * 100 + m->reference().code * 10 +
           (m->none() == nullptr);
}
