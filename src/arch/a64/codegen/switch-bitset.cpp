/* Dispatch one stacked case run with a bounded membership mask. The selector
 * remains borrowed; only the index and shifted mask own temporaries.
 */
#include "../../../codegen/codegen-internal.h"
