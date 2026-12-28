// missed: behind a brace that ends no declaration
struct Own {
    int a;
}
#include "within-names.h"
own_behind_class = {WITHIN_NAME};
