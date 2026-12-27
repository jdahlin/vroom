/* [temp.expl.spec]/1.5, [class.static.data]/3: a const static data member the class only declares, with an
   initializer in the template's definition outside it, specialized (Qt's
   QLoggingCategoryMacroHolder<Which>::IsOutputEnabled) */
enum Level { Debug, Info, Warning };
template <Level Which> struct Holder {
    static const bool enabled;
    static const int count;
    bool get() const { return enabled; }
};
template <Level Which> const bool Holder<Which>::enabled = true;
template <Level Which> const int Holder<Which>::count = 3;
template <> const bool Holder<Debug>::enabled = false;
template <> const int Holder<Info>::count = 4;
int main()
{
    if (Holder<Debug>().get() || !Holder<Info>().get() || !Holder<Warning>().get())
        return 1;
    return Holder<Debug>::count == 3 && Holder<Info>::count == 4 ? 0 : 2;
}
