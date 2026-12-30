/* the module `driver`: what src/include/driver/driver.h declares (doc/PLAN-modules.md, MO9) */
module;

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <stdbool.h>
#include "frontend/cplusplus/prefix-fact.h"

export module driver;

export extern "C++" {
#include "driver/driver.h"
}
