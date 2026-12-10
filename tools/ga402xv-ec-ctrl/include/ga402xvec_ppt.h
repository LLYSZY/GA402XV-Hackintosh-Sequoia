// Transactional PPT (A0+A3) apply with rollback. Pure C, no OS deps.
#pragma once
#include "ga402xvec_abi.h"

typedef bool (*ga_rd_fn)(void *ctx, uint32_t id, uint32_t *out);
typedef bool (*ga_wr_fn)(void *ctx, uint32_t id, uint32_t v);

typedef enum {
    GA_PPT_OK = 0,
    GA_PPT_BAD_VALUE,      /* rejected by limits, nothing written */
    GA_PPT_READ_FAIL,      /* could not snapshot old A0, nothing written */
    GA_PPT_A0_FAIL,        /* A0 write failed, nothing changed */
    GA_PPT_ROLLED_BACK,    /* A3 failed, A0 restored to old value */
    GA_PPT_INCONSISTENT    /* A3 failed AND rollback failed */
} ga_ppt_result;

static inline ga_ppt_result ga402xvec_ppt_apply(void *ctx, ga_rd_fn rd, ga_wr_fn wr, uint32_t w) {
    if (!ga402xvec_validate_write(GA_ID_PPT_A0, &w, 1)) return GA_PPT_BAD_VALUE;
    uint32_t old = 0;
    if (!rd(ctx, GA_ID_PPT_A0, &old)) return GA_PPT_READ_FAIL;
    if (!wr(ctx, GA_ID_PPT_A0, w)) return GA_PPT_A0_FAIL;
    if (wr(ctx, GA_ID_PPT_A3, w)) return GA_PPT_OK;
    bool okOld = ga402xvec_validate_write(GA_ID_PPT_A0, &old, 1);
    if (okOld && wr(ctx, GA_ID_PPT_A0, old)) return GA_PPT_ROLLED_BACK;
    return GA_PPT_INCONSISTENT;
}
