#pragma once

#if defined(__x86_64__) || defined(_M_X64) || defined(__i386__) || defined(_M_IX86)
#include <emmintrin.h>
#include <xmmintrin.h>
#else
#include <arm_neon.h>
typedef float32x4_t __m128;
static inline __m128 _mm_setzero_ps(void) { return vdupq_n_f32(0.0f); }
static inline __m128 _mm_set1_ps(float v) { return vdupq_n_f32(v); }
static inline __m128 _mm_set_ps(float w, float z, float y, float x) {
    float a[4] = {x, y, z, w};
    return vld1q_f32(a);
}
static inline __m128 _mm_add_ps(__m128 a, __m128 b) { return vaddq_f32(a, b); }
static inline __m128 _mm_sub_ps(__m128 a, __m128 b) { return vsubq_f32(a, b); }
static inline __m128 _mm_mul_ps(__m128 a, __m128 b) { return vmulq_f32(a, b); }
static inline __m128 _mm_div_ps(__m128 a, __m128 b) { return vdivq_f32(a, b); }
static inline __m128 _mm_min_ps(__m128 a, __m128 b) { return vminq_f32(a, b); }
static inline __m128 _mm_max_ps(__m128 a, __m128 b) { return vmaxq_f32(a, b); }
static inline __m128 _mm_sqrt_ps(__m128 a) { return vsqrtq_f32(a); }
static inline __m128 _mm_load_ps(const float *p) { return vld1q_f32(p); }
static inline __m128 _mm_loadu_ps(const float *p) { return vld1q_f32(p); }
static inline void _mm_store_ps(float *p, __m128 a) { vst1q_f32(p, a); }
static inline void _mm_storeu_ps(float *p, __m128 a) { vst1q_f32(p, a); }
#endif
