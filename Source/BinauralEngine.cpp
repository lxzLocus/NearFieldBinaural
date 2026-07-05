#include "BinauralEngine.h"
#include <cmath>

namespace
{
    constexpr float kPi = 3.14159265358979323846f;

    // Transparent below ~0.9, then a smooth knee that asymptotes below 1.0.
    inline float softClip (float x) noexcept
    {
        constexpr float t = 0.9f;
        const float a = std::abs (x);
        if (a <= t) return x;
        const float over = (a - t) / (1.0f - t);
        const float shaped = t + (1.0f - t) * std::tanh (over);
        return x < 0.0f ? -shaped : shaped;
    }
}

//==============================================================================
void BinauralEngine::Biquad::setLowShelf (double sr, double freq, double gainDb)
{
    if (std::abs (gainDb) < 0.01)   // treat as bypass
    {
        b0 = 1; b1 = 0; b2 = 0; a1 = 0; a2 = 0;
        return;
    }

    const double A     = std::pow (10.0, gainDb / 40.0);
    const double w0    = 2.0 * kPi * juce::jlimit (20.0, sr * 0.45, freq) / sr;
    const double cosw0 = std::cos (w0);
    const double sinw0 = std::sin (w0);
    const double alpha = sinw0 / 2.0 * std::sqrt (2.0);       // shelf slope S = 1
    const double twoSqrtAalpha = 2.0 * std::sqrt (A) * alpha;

    const double b0n =        A * ((A + 1) - (A - 1) * cosw0 + twoSqrtAalpha);
    const double b1n =  2.0 * A * ((A - 1) - (A + 1) * cosw0);
    const double b2n =        A * ((A + 1) - (A - 1) * cosw0 - twoSqrtAalpha);
    const double a0n =            (A + 1) + (A - 1) * cosw0 + twoSqrtAalpha;
    const double a1n = -2.0     * ((A - 1) + (A + 1) * cosw0);
    const double a2n =            (A + 1) + (A - 1) * cosw0 - twoSqrtAalpha;

    b0 = b0n / a0n; b1 = b1n / a0n; b2 = b2n / a0n;
    a1 = a1n / a0n; a2 = a2n / a0n;
}

//==============================================================================
BinauralEngine::BinauralEngine() = default;

void BinauralEngine::prepare (double sr, int /*maxBlock*/)
{
    sampleRate  = sr;
    xfadeLen    = juce::jmax (1, (int) (0.006 * sr));   // ~6 ms
    reset();
    dirtyDir.store (1);
    haveCurrent = false;
    lastIndex   = -1;
    lastProx    = -1.0f;
}

void BinauralEngine::reset()
{
    history.fill (0.0f);
    writePos = 0;
    shelfL.reset();
    shelfR.reset();
    wetCurrent = wetTarget;
    xfadePos   = xfadeLen;   // not fading
}

void BinauralEngine::setHrirData (const HrirData* data)
{
    hrir        = data;
    haveCurrent = false;     // force a fresh apply on next block
    lastIndex   = -1;
    dirtyDir.store (1);
}

void BinauralEngine::setDirection (float azDeg, float elDeg, float distanceMetres)
{
    if (azDeg != reqAz || elDeg != reqEl || distanceMetres != reqDist
        || proximity != lastProx)
    {
        reqAz = azDeg; reqEl = elDeg; reqDist = distanceMetres;
        lastProx = proximity;
        dirtyDir.store (1);
    }
}

//==============================================================================
void BinauralEngine::applyDirectionNow (float azDeg, float elDeg, float distMetres)
{
    if (hrir == nullptr || ! hrir->isValid())
        return;

    const int idx = hrir->findNearest (azDeg, elDeg, distMetres);
    if (idx < 0)
        return;

    // Fetch the base HRIR pair (resampled to host rate).
    std::array<float, kMaxLen> baseL {}, baseR {};
    const int lenL = hrir->fillHrir (idx, 0, sampleRate, baseL.data(), kMaxLen);
    const int lenR = hrir->fillHrir (idx, 1, sampleRate, baseR.data(), kMaxLen);
    const int len  = juce::jmin (lenL, lenR);
    if (len <= 0)
        return;

    // ---- Distance loudness + near-field model -----------------------------
    const float dist = juce::jlimit (0.05f, 8.0f, distMetres);
    const float s    = std::sin (azDeg * kPi / 180.0f);         // +1 = left

    // Distance -> loudness: near = loud, far = quiet, mapped over log-distance
    // and always kept at or below 0 dBFS so pulling the source close can never
    // clip. This is the main audible distance cue. Auto Gain off = flat level.
    const float dNear = 0.1f, dFar = 5.0f, rangeDb = 30.0f;
    const float dc = juce::jlimit (dNear, dFar, dist);
    const float t  = std::log (dc / dNear) / std::log (dFar / dNear);   // 0 near .. 1 far
    const float distGain = autoGain ? juce::Decibels::decibelsToGain (-rangeDb * t) : 1.0f;

    // Near-field extrapolation: below the set's shortest measured distance the
    // HRIR spectrum is frozen (nearest layer), so ramp the synthetic proximity
    // emphasis up as the source gets closer than the data allows. This keeps the
    // "pushing closer" sensation going even where there is no measured HRIR.
    const float measuredMin = hrir->getMinDistance();
    const float belowData = (dist < measuredMin)
        ? juce::jlimit (0.0f, 1.0f, (measuredMin - dist) / juce::jmax (0.1f, measuredMin))
        : 0.0f;

    // Proximity emphasis, stronger when close. Strengthened ILD: a source right
    // at the ear has a big inter-aural level difference. The safety cap below
    // then normalises the peak so this reads as strong lateralisation, not just
    // loudness.
    const float pf = juce::jlimit (0.0f, 1.0f, juce::jmax (proximity * (1.0f - t), belowData));
    const float extraIldDb = juce::jlimit (0.0f, 13.0f, 13.0f * pf * std::abs (s));
    const float leftExtra  = 0.7f * (s >= 0.0f ? +extraIldDb : -extraIldDb);
    float gL = distGain * juce::Decibels::decibelsToGain (+leftExtra);
    float gR = distGain * juce::Decibels::decibelsToGain (-leftExtra);

    // Safety cap (keeps the near-louder-than-far ordering; also turns the big
    // near ILD into a loud, strongly-lateralised image instead of clipping).
    const float m = juce::jmax (gL, gR);
    if (m > 0.98f) { const float k = 0.98f / m; gL *= k; gR *= k; }

    for (int i = 0; i < len; ++i) { tgtL[(size_t) i] = baseL[(size_t) i] * gL;
                                    tgtR[(size_t) i] = baseR[(size_t) i] * gR; }
    tgtLen = len;

    // Proximity bass (the "close" timbre). A base boost on BOTH ears so it works
    // even for front-centre sources (azimuth 0, where ILD is zero), plus extra
    // low end on the near ear for lateral sources.
    const float closeBassDb = juce::jlimit (0.0f, 11.0f, 8.0f * pf);
    const float baseBass = closeBassDb * 0.6f;
    const float sideBass = closeBassDb * 0.5f;
    shelfL.setLowShelf (sampleRate, 320.0, baseBass + sideBass * juce::jmax (0.0f,  s));
    shelfR.setLowShelf (sampleRate, 320.0, baseBass + sideBass * juce::jmax (0.0f, -s));

    // ---- Crossfade bookkeeping -------------------------------------------
    if (! haveCurrent)
    {
        curL = tgtL; curR = tgtR; curLen = tgtLen;
        haveCurrent = true;
        xfadePos = xfadeLen;                 // no fade for the very first set
    }
    else
    {
        if (xfadePos < xfadeLen)             // a fade was still running: commit it
        {
            curL = tgtL; curR = tgtR; curLen = tgtLen;
        }
        xfadePos = 0;                        // start fading old -> new
    }

    lastIndex = idx;
}

//==============================================================================
float BinauralEngine::firAt (const float* c, int len, int /*unused*/) const
{
    float acc = 0.0f;
    const int wp = writePos;
    for (int k = 0; k < len; ++k)
        acc += c[k] * history[(size_t) ((wp - k) & kHistoryMask)];
    return acc;
}

void BinauralEngine::process (const float* monoIn, float* outL, float* outR, int numSamples)
{
    if (dirtyDir.exchange (0) != 0 || ! haveCurrent)
        applyDirectionNow (reqAz, reqEl, reqDist);

    const float wetInc = 1.0f / juce::jmax (1, (int) (0.01 * sampleRate)); // ~10 ms glide

    for (int i = 0; i < numSamples; ++i)
    {
        const float x = monoIn[i];
        writePos = (writePos + 1) & kHistoryMask;
        history[(size_t) writePos] = x;

        float l = haveCurrent ? firAt (curL.data(), curLen, 0) : 0.0f;
        float r = haveCurrent ? firAt (curR.data(), curLen, 0) : 0.0f;

        if (xfadePos < xfadeLen)
        {
            const float t  = (float) xfadePos / (float) xfadeLen;
            const float lt = firAt (tgtL.data(), tgtLen, 0);
            const float rt = firAt (tgtR.data(), tgtLen, 0);
            l = l * (1.0f - t) + lt * t;
            r = r * (1.0f - t) + rt * t;

            if (++xfadePos >= xfadeLen)
            {
                curL = tgtL; curR = tgtR; curLen = tgtLen;
            }
        }

        l = softClip (shelfL.process (l));
        r = softClip (shelfR.process (r));

        // Wet/dry glide (dry = mono source, centred).
        if (wetCurrent < wetTarget) wetCurrent = juce::jmin (wetTarget, wetCurrent + wetInc);
        else if (wetCurrent > wetTarget) wetCurrent = juce::jmax (wetTarget, wetCurrent - wetInc);

        const float dryGain = 1.0f - wetCurrent;
        outL[i] = l * wetCurrent + x * dryGain;
        outR[i] = r * wetCurrent + x * dryGain;
    }
}
