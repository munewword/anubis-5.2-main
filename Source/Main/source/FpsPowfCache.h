#ifndef _FPS_POWF_CACHE_H_
#define _FPS_POWF_CACHE_H_

#ifndef ENABLE_FPS_POWF_CACHE
#define ENABLE_FPS_POWF_CACHE 1
#endif

#include "steady_clock.h"
#include <math.h>

// FpsPowfCache.h - direct-mapped cache for powf(base, FPS_ANIMATION_FACTOR).
//
// The FPS normalizer (gsteady_clock->GetNormalizerFps()) is constant within a
// frame, so powf() results for a given base can be reused across calls until
// the normalizer changes. The cache is invalidated whenever the normalizer
// changes. On a miss it computes powf() literally, producing bit-identical
// results to the original call sites powf(base, FPS_ANIMATION_FACTOR).
//
// All internals use static (internal linkage per translation unit) so this
// header can be included from more than one .cpp without ODR conflicts.

#if ENABLE_FPS_POWF_CACHE

enum { FPS_POWF_CACHE_SLOTS = 16 };

struct SFpsPowfEntry
{
	unsigned int m_keyBits;	// bit pattern of the base float (0 = empty slot)
	float        m_value;	// cached powf(base, normalizer)
};

static SFpsPowfEntry g_fpsPowfCache[FPS_POWF_CACHE_SLOTS];
static double        g_fpsPowfNormalizer = 0.0;	// normalizer value at last fill

static float PowfFpsCached(float base)
{
	union { float f; unsigned int u; } keyPun;
	keyPun.f = base;
	const unsigned int keyBits = keyPun.u;

	const double normalizer = gsteady_clock->GetNormalizerFps();

	// Normalizer changed -> cached values are stale; reset every slot.
	if (normalizer != g_fpsPowfNormalizer)
	{
		g_fpsPowfNormalizer = normalizer;
		for (int s = 0; s < FPS_POWF_CACHE_SLOTS; ++s)
			g_fpsPowfCache[s].m_keyBits = 0;
	}

	const unsigned int slot = keyBits & (unsigned int)(FPS_POWF_CACHE_SLOTS - 1);
	SFpsPowfEntry& e = g_fpsPowfCache[slot];

	if (e.m_keyBits == keyBits && e.m_keyBits != 0)
		return e.m_value;	// hit

	// Miss: compute literally. 'normalizer' holds the exact value returned by
	// gsteady_clock->GetNormalizerFps(), so powf(base, normalizer) is
	// bit-identical to powf(base, FPS_ANIMATION_FACTOR) at the call site.
	const float result = powf(base, normalizer);
	e.m_keyBits = keyBits;
	e.m_value = result;
	return result;
}

#else // ENABLE_FPS_POWF_CACHE == 0 -> baseline literal, no cache

static float PowfFpsCached(float base)
{
	return powf(base, gsteady_clock->GetNormalizerFps());
}

#endif // ENABLE_FPS_POWF_CACHE

#endif // _FPS_POWF_CACHE_H_