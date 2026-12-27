// A class whose private type one other class may name
#pragma once
struct NamesHidden;
class HasHidden
{
    using Hidden = int;
    friend NamesHidden;
};
