#pragma once

// The pinned object frontend uses VW as its local texture-view accessor.
// Parse the CPU SIMD helpers first, then remove their unrelated VW macro.
#include "host.h"
#undef VW
