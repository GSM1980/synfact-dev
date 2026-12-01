/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef MD_EFM_RATE_H
#define MD_EFM_RATE_H
/* A 32-sample voice block still covers the same elapsed time. The
 * lower-rate voices write each endpoint to both words of its pair. */
#if defined(MD_ST_TARGET) && !defined(MD_ST_NO_NATIVE)
#define MD_EFM_BD_STRIDE 2u
#define MD_EFM_XT_STRIDE 2u
#define MD_EFM_CP_STRIDE 2u
#define MD_EFM_RS_STRIDE 2u
#else
#define MD_EFM_BD_STRIDE 1u
#define MD_EFM_XT_STRIDE 1u
#define MD_EFM_CP_STRIDE 1u
#define MD_EFM_RS_STRIDE 1u
#endif

#define MD_EFM_RATE_HALF (((MD_EFM_BD_STRIDE - 1u) << 14) | \
                          ((MD_EFM_XT_STRIDE - 1u) << 16) | \
                          ((MD_EFM_CP_STRIDE - 1u) << 17) | \
                          ((MD_EFM_RS_STRIDE - 1u) << 18))
#endif
