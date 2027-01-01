/* what a rule may ask, and the constant evaluator: every header of the directory, for the
   module's files (doc/PLAN-modules.md, MO9) */
module;

#include <algorithm>
#include <array>
#include <cstdint>
#include <ranges>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <string_view>
#include <type_traits>
#include "common/big-integer.h"
#include "common/fail.h"
#include "frontend/record-placement.h"
#include "frontend/spelling.h"

module cplusplus:context;

import :internal;
import :model;
import :syntax;

extern "C++" {
#include "analysed.h"
#include "big-integer.h"
#include "block-entities.h"
#include "case-match.h"
#include "class-layout.h"
#include "context.h"
#include "diagnostic-text.h"
#include "diagnostics.h"
#include "encodable.h"
#include "equivalence.h"
#include "evaluation/evaluator.h"
#include "evaluation/memory.h"
#include "evaluation/subobject.h"
#include "exception-specification.h"
#include "expression-nodes.h"
#include "expression-printer.h"
#include "list-conversions.h"
#include "lists.h"
#include "measurement.h"
#include "overriders.h"
#include "restore.h"
#include "source.h"
#include "specializations.h"
#include "staged-node.h"
#include "statement-nodes.h"
#include "unexpanded.h"
#include "well-formed.h"
#include "written-signature.h"
#include "../diagnostic-sink.h"
} // extern "C++"
