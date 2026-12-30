/* Numbers two threads share: one sets, the other reads, without a lock (a cancel, a count for the bar). C11's own: plain reads and writes of them are whole and in order,
 * which "volatile" never promised. Zeroed memory is a good 0 on every system we build for */
#pragma once
#include <stdint.h>
typedef _Atomic int atom_int;
typedef _Atomic int64_t atom_i64;
