#ifndef FIC_STAT_AGG_H
#define FIC_STAT_AGG_H

#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Lightweight 64-bit Welford online statistical accumulator (~36 B).
 * Used for periodic AGG KPI log records (min, max, mean, stddev, count).
 */
typedef struct {
    uint32_t count;
    double   mean;
    double   m2;
    float    min_val;
    float    max_val;
    float    last_val;
} FicStatAgg_t;

static inline void fic_stat_agg_reset(FicStatAgg_t *a)
{
    if (!a) {
        return;
    }
    a->count    = 0U;
    a->mean     = 0.0;
    a->m2       = 0.0;
    a->min_val  = 0.0f;
    a->max_val  = 0.0f;
    a->last_val = 0.0f;
}

static inline void fic_stat_agg_push(FicStatAgg_t *a, float x)
{
    if (!a || !isfinite(x)) {
        return;
    }
    a->last_val = x;
    if (a->count == 0U) {
        a->min_val = x;
        a->max_val = x;
        a->mean    = (double)x;
        a->m2      = 0.0;
        a->count   = 1U;
        return;
    }
    if (x < a->min_val) {
        a->min_val = x;
    }
    if (x > a->max_val) {
        a->max_val = x;
    }
    a->count++;
    const double delta = (double)x - a->mean;
    a->mean += delta / (double)a->count;
    const double delta2 = (double)x - a->mean;
    a->m2 += delta * delta2;
}

static inline float fic_stat_agg_mean(const FicStatAgg_t *a)
{
    if (!a || a->count == 0U) {
        return 0.0f;
    }
    return (float)a->mean;
}

static inline float fic_stat_agg_stddev(const FicStatAgg_t *a)
{
    if (!a || a->count < 2U) {
        return 0.0f;
    }
    const double var = a->m2 / (double)(a->count - 1U);
    return (var > 0.0) ? (float)sqrt(var) : 0.0f;
}

#ifdef __cplusplus
}
#endif

#endif // FIC_STAT_AGG_H
