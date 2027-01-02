/* edit-distance.h: how far a misspelled name is from another */
#ifndef VCC_FRONTEND_EDIT_DISTANCE_H
#define VCC_FRONTEND_EDIT_DISTANCE_H

#include <cstddef>
#include <string_view>

#include "host/cpu.h"
#include "common/keep-extremum.h"

namespace frontend
{

/* the insertions, removals and replacements that make b of a (Levenshtein's
   distance); max + 1 when more than max */
inline int edit_distance(std::string_view a, std::string_view b, int max)
{
    int m = static_cast<int>(a.size());
    int n = static_cast<int>(b.size());
    if (m - n > max || n - m > max)
        return max + 1;
    int *row = VALLOCA(int, b.size() + 1);
    for (int j = 0; j <= n; j++)
        row[j] = j;
    for (int i = 1; i <= m; i++) {
        int diagonal = row[0];
        int best = row[0] = i;
        for (int j = 1; j <= n; j++) {
            int up = row[j];
            int v = diagonal + (a[static_cast<size_t>(i - 1)] !=
                                b[static_cast<size_t>(j - 1)]);
            common::keep_min(v, up + 1);
            common::keep_min(v, row[j - 1] + 1);
            diagonal = up;
            row[j] = v;
            common::keep_min(best, v);
        }
        if (best > max)
            return max + 1;
    }
    return row[n];
}

} // namespace frontend
#endif
