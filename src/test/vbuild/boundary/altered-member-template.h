// A member template of a name that another file has as a value
#pragma once
struct HasLimitTemplate {
    template <int> static int limit_of();
};
