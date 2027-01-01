/* read behind the library, and names what no file before it does */
#pragma once
#ifndef HAS_LATER
#error "the header that has later::epsilon comes before this file"
#endif
inline later::epsilon from_later;
