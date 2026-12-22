// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "../framegen.h"
#ifdef __cplusplus
extern "C" {
#endif
extern bool xc_lsfg_supported;

void xc_mihawk_release(void);
void xc_lsfg_release(void);
bool xc_lsfg_ready(uint32_t w, uint32_t h, VkImage a, VkImageView av, VkImage b, VkImageView bv,
                   VkImage target, VkImageView view);
bool xc_lsfg_warm(unsigned current,bool reset);
bool xc_lsfg_record(VkCommandBuffer cb, uint32_t slot, unsigned current, bool reset, bool requested);
bool xc_lsfg_gpu_ns(uint32_t slot, uint64_t *ns);
#ifdef __cplusplus
}
#endif
