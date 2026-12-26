// SPDX-License-Identifier: GPL-3.0-or-later
// 自制的两片目标，只用作链接数据，在测试进程中从不调用。
#include <nxrecomp/ctx.h>
extern "C" {
extern void xc_test_callback(Ctx*);
#ifdef SAMPLE_BODY
// 强制在代码和可写段之间产生 PC32 引用。
static volatile uint64_t counter;
void f_1000(Ctx* c){counter=counter+1;xc_test_callback(c);}
void u_1000(Ctx* c,uint64_t){f_1000(c);}
#ifdef SAMPLE_UNKNOWN
void unrelated(Ctx*){}
#endif
#else
void f_1000(Ctx*);
void u_1000(Ctx*,uint64_t);
extern const FnEntry xc_native_fns_0[]={{0x1000,f_1000}};
extern const NxResume xc_native_resume_0[]={{0x1010,u_1000}};
#ifdef SAMPLE_BAD
extern const uint32_t xc_native_abi_0[]={NXRECOMP_ABI_VERSION,NXRECOMP_ABI_VERSION};
#else
extern const uint32_t xc_native_abi_0=NXRECOMP_ABI_VERSION;
#endif
#endif
}
