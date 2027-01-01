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
    lastSearchDist = -1.0f;
    baseLen     = 0;
    lastGL = lastGR = -1.0f;
    shelfInit   = false;

    // ~30 ms glide: fast enough to track automation, slow enough that the
    // 64-sample coefficient steps stay inaudible.
    smAz.reset        (sr, 0.03);
    smEl.reset        (sr, 0.03);
    smLogDist.reset   (sr, 0.03);
    smProximity.reset (sr, 0.03);
    smoothInit = false;   // snap to the requested values on first process()
    samplesSinceUpdate = kUpdateInterval;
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
    lastSearchDist = -1.0f;
    baseLen     = 0;
    shelfInit   = false;
    dirtyDir.store (1);
}

void BinauralEngine::setDirection (float azDeg, float elDeg, float distanceMetres)
{
    reqAz = azDeg; reqEl = elDeg; reqDist = distanceMetres;
    if (smoothInit)
    {
        smAz.setTargetValue (azDeg);
        smEl.setTargetValue (elDeg);
        smLogDist.setTargetValue (std::log (juce::jmax (0.05f, distanceMetres)));
    }
}

//==============================================================================
void BinauralEngine::applyDirectionNow (float azDeg, float elDeg, float distMetres)
{
    if (hrir == nullptr || ! hrir->isValid())
        return;

    appliedAz = azDeg; appliedEl = elDeg;
    appliedDist = distMetres; appliedProx = proximity;

    // Reuse the previous measurement when the direction has barely moved
    // (sub-degree / ~1% distance): findNearest() linearly scans every
    // measurement, which is the expensive part of an update. The gains
    // below still use the exact current values, so only the HRIR choice
    // is quantised, by far less than the measurement grid spacing.
    const bool searchCached = lastIndex >= 0 && lastSearchDist > 0.0f
        && std::abs (azDeg - lastSearchAz) < 0.25f
        && std::abs (elDeg - lastSearchEl) < 0.25f
        && std::abs (distMetres - lastSearchDist) < 0.01f * lastSearchDist;
    const int idx = searchCached ? lastIndex
                                 : hrir->findNearest (azDeg, elDeg, distMetres);
    if (idx < 0)
        return;
    if (! searchCached)
    {
        lastSearchAz = azDeg; lastSearchEl = elDeg; lastSearchDist = distMetres;
    }

    // Fetch the base HRIR pair (resampled to host rate), cached per index.
    if (idx != lastIndex || baseLen <= 0)
    {
        const int lenL = hrir->fillHrir (idx, 0, sampleRate, baseL.data(), kMaxLen);
        const int lenR = hrir->fillHrir (idx, 1, sampleRate, baseR.data(), kMaxLen);
        baseLen = juce::jmin (lenL, lenR);
        if (baseLen <= 0)
            return;
    }
    const int len = baseLen;

    // ---- Distance loudness + near-field model -----------------------------
    const float dist = juce::jlimit (0.05f, 8.0f, distMetres);
    const float s    = std::sin (azDeg * kPi / 180.0f);         // +1 = left

    // Distance -> loudness, referenced to 1 m = 0 dB (the parameter default
    // and a natural listening distance), following 1/r: pulling closer
    // boosts up to a +12 dB cap, pushing away attenuates. Previously the
    // reference was 0.1 m = 0 dB, which put the 1 m default at about
    // -17.7 dB and made "close" mostly a loudness ramp from very quiet.
    // Auto Gain off = flat level.
    const float distDb = juce::jlimit (-24.0f, 12.0f,
                                       -20.0f * std::log10 (dist));   // dist in m, ref 1 m
    const float distGain = autoGain ? juce::Decibels::decibelsToGain (distDb) : 1.0f;

    // Proximity strength still ramps over log-distance (0.1 m = full,
    // 5 m = none); this only shapes the synthetic emphasis, not loudness.
    const float dNear = 0.1f, dFar = 5.0f;
    const float dc = juce::jlimit (dNear, dFar, dist);
    const float t  = std::log (dc / dNear) / std::log (dFar / dNear);   // 0 near .. 1 far

    // Near-field extrapolation: below the set's shortest measured distance the
    // HRIR spectrum is frozen (nearest layer), so ramp the synthetic proximity
    // emphasis up as the source gets closer than the data allows. This keeps the
    // "pushing closer" sensation going even where there is no measured HRIR.
    const float measuredMin = hrir->getMinDistance();
    const float belowData = (dist < measuredMin)
        ? juce::jlimit (0.0f, 1.0f, (measuredMin - dist) / juce::jmax (0.1f, measuredMin))
        : 0.0f;

    // A measured near-field set already contains the real near-field ILD and
    // spectral change, so applying the full synthetic emphasis on top double-
    // counts it. Weaken the synthetic part for such sets; below the measured
    // range belowData still ramps it back up, where the data runs out.
    const float syntheticScale = hrir->isNearField() ? 0.35f : 1.0f;

    // Proximity emphasis, stronger when close. Strengthened ILD: a source right
    // at the ear has a big inter-aural level difference (extraIldDb is the
    // total left/right difference, split evenly between the ears).
    const float pf = juce::jlimit (0.0f, 1.0f,
                                   juce::jmax (proximity * (1.0f - t) * syntheticScale,
                                               belowData));
    const float extraIldDb = 13.0f * pf * std::abs (s);
    const float leftExtra  = 0.5f * (s >= 0.0f ? +extraIldDb : -extraIldDb);
    float gL = distGain * juce::Decibels::decibelsToGain (+leftExtra);
    float gR = distGain * juce::Decibels::decibelsToGain (-leftExtra);

    // Safety cap at the same +12 dB ceiling as the distance boost, so the
    // near boost is actually audible instead of being normalised away;
    // the soft clipper after the shelves remains the final guard.
    const float maxEarGain = juce::Decibels::decibelsToGain (12.0f);
    const float m = juce::jmax (gL, gR);
    if (m > maxEarGain) { const float k = maxEarGain / m; gL *= k; gR *= k; }

    // Proximity bass (the "close" timbre). A base boost on BOTH ears so it works
    // even for front-centre sources (azimuth 0, where ILD is zero), plus extra
    // low end on the near ear for lateral sources. Gains glide towards their
    // targets at each update so coefficient changes never step.
    const float closeBassDb = juce::jlimit (0.0f, 11.0f, 8.0f * pf);
    const float baseBass = closeBassDb * 0.6f;
    const float sideBass = closeBassDb * 0.5f;
    const float targetShelfL = baseBass + sideBass * juce::jmax (0.0f,  s);
    const float targetShelfR = baseBass + sideBass * juce::jmax (0.0f, -s);
    targetShelfLDb = targetShelfL;
    targetShelfRDb = targetShelfR;
    if (! shelfInit)
    {
        shelfGainLDb = targetShelfL;
        shelfGainRDb = targetShelfR;
        shelfInit = true;
    }
    else
    {
        constexpr float kShelfGlide = 0.35f;   // per 64-sample update
        shelfGainLDb += kShelfGlide * (targetShelfL - shelfGainLDb);
        shelfGainRDb += kShelfGlide * (targetShelfR - shelfGainRDb);
    }
    shelfL.setLowShelf (sampleRate, 320.0, shelfGainLDb);
    shelfR.setLowShelf (sampleRate, 320.0, shelfGainRDb);

    // ---- FIR coefficients + crossfade bookkeeping -------------------------
    const bool firChanged = ! haveCurrent || idx != lastIndex
        || std::abs (gL - lastGL) > 1.0e-4f
        || std::abs (gR - lastGR) > 1.0e-4f;
    lastIndex = idx;
    if (! firChanged)
        return;   // shelf-only update; don't restart the crossfade

    if (haveCurrent && xfadePos < xfadeLen)
    {
        // A fade was still running: commit the *blended* coefficients
        // (current output mix) before overwriting the target, so
        // interrupting a fade never snaps to either endpoint.
        const float f = (float) xfadePos / (float) xfadeLen;
        const int blendLen = juce::jmax (curLen, tgtLen);
        for (int i = 0; i < blendLen; ++i)
        {
            const float cl = i < curLen ? curL[(size_t) i] : 0.0f;
            const float cr = i < curLen ? curR[(size_t) i] : 0.0f;
            const float tl = i < tgtLen ? tgtL[(size_t) i] : 0.0f;
            const float tr = i < tgtLen ? tgtR[(size_t) i] : 0.0f;
            curL[(size_t) i] = cl * (1.0f - f) + tl * f;
            curR[(size_t) i] = cr * (1.0f - f) + tr * f;
        }
        curLen = blendLen;
    }

    for (int i = 0; i < len; ++i) { tgtL[(size_t) i] = baseL[(size_t) i] * gL;
                                    tgtR[(size_t) i] = baseR[(size_t) i] * gR; }
    tgtLen = len;
    lastGL = gL; lastGR = gR;

    if (! haveCurrent)
    {
        curL = tgtL; curR = tgtR; curLen = tgtLen;
        haveCurrent = true;
        xfadePos = xfadeLen;                 // no fade for the very first set
    }
    else
    {
        xfadePos = 0;                        // start fading old -> new
    }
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
    if (! smoothInit)
    {
        // First block after prepare(): snap to the requested values so the
        // source does not glide in from the defaults.
        smAz.setCurrentAndTargetValue (reqAz);
        smEl.setCurrentAndTargetValue (reqEl);
        smLogDist.setCurrentAndTargetValue (std::log (juce::jmax (0.05f, reqDist)));
        smProximity.setCurrentAndTargetValue (reqProximity);
        proximity = reqProximity;
        smoothInit = true;
    }

    // Discrete changes (auto-gain toggle, HRTF swap) force an update at the
    // next throttle tick instead of waiting for a parameter to move.
    if (dirtyDir.exchange (0) != 0)
    {
        samplesSinceUpdate = kUpdateInterval;
        appliedDist = -1.0f;   // defeat the change detection below
        appliedProx = -1.0f;
    }

    if (! haveCurrent)
        applyDirectionNow (smAz.getCurrentValue(), smEl.getCurrentValue(),
                           std::exp (smLogDist.getCurrentValue()));

    const float wetInc = 1.0f / juce::jmax (1, (int) (0.01 * sampleRate)); // ~10 ms glide

    for (int i = 0; i < numSamples; ++i)
    {
        // Advance the smoothers every sample; rebuild coefficients at most
        // every kUpdateInterval samples, and only if something moved.
        const float curAz   = smAz.getNextValue();
        const float curEl   = smEl.getNextValue();
        const float curDist = std::exp (smLogDist.getNextValue());
        proximity = smProximity.getNextValue();

        if (++samplesSinceUpdate >= kUpdateInterval)
        {
            samplesSinceUpdate = 0;
            if (std::abs (curAz - appliedAz) > 0.01f
                || std::abs (curEl - appliedEl) > 0.01f
                || std::abs (curDist - appliedDist) > 0.001f * juce::jmax (0.05f, appliedDist)
                || std::abs (proximity - appliedProx) > 0.001f
                || std::abs (shelfGainLDb - targetShelfLDb) > 0.01f
                || std::abs (shelfGainRDb - targetShelfRDb) > 0.01f)
            {
                applyDirectionNow (curAz, curEl, curDist);
            }
        }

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
