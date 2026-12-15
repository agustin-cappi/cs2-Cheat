#pragma once

#include <cstdio>

#ifdef CS2_HV_DEBUG
    #define hv_log(fmt, ...)  std::fprintf(stderr, "[hv] " fmt "\n", ##__VA_ARGS__)
    #define hv_logf(fmt, ...) std::fprintf(stderr, "[hv] " fmt, ##__VA_ARGS__)
#else
    #define hv_log(fmt, ...)  ((void)0)
    #define hv_logf(fmt, ...) ((void)0)
#endif
