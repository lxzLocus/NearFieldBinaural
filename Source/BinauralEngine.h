#pragma once

#include "JuceIncludes.h"
#include "HrirData.h"
#include <array>

/**
    Real-time binaural renderer.

    - Takes a mono source and convolves it with a left/right HRIR pair chosen
      for the current direction (nearest measured direction from HrirData).
    - When the direction changes, it crossfades the OUTPUT of the old and new
      FIR filters over a short window, so moving the source never clicks.
    - A near-field model on top adds distance gain, extra inter-aural level
      difference, and a near-ear bass shelf, to strengthen the "right at your
      ear" sensation.

    All setXxx() calls are safe from the audio thread (they only touch plain
    members that process() reads). setHrirData() must be called while the host
    has processing suspended.
*/
class BinauralEngine
{
public:
    BinauralEngine();

    void prepare (double sampleRate, int maxBlockSize);
    void reset();

    // Swap the active HRTF set. Call with processing suspended.
    void setHrirData (const HrirData* data);

    // Direction of the source, degrees / metres.
    void setDirection (float azDeg, float elDeg, float distanceMetres);

    // 0 = no near-field emphasis, 1 = maximum.
    void setProximity (float amount01) { proximity = juce::jlimit (0.0f, 1.0f, amount01); }

    // When on, cap the per-ear gain so pulling the source close never boosts
    // the level past unity (prevents the "close = clipping" problem). ILD and
    // spectral near-field cues are preserved; only the loudness is tamed.
    void setAutoGain (bool shouldAuto)
    {
        if (shouldAuto != autoGain) { autoGain = shouldAuto; dirtyDir.store (1); }
    }

    // 0 = dry (centre), 1 = full binaural.
    void setWet (float wet01) { wetTarget = juce::jlimit (0.0f, 1.0f, wet01); }

    void process (const float* monoIn, float* outL, float* outR, int numSamples);

private:
    struct Biquad
    {
        // Direct-form I low-shelf. setLowShelf sets the coefficients.
        double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
        double x1 = 0, x2 = 0, y1 = 0, y2 = 0;
        void reset() { x1 = x2 = y1 = y2 = 0; }
        void setLowShelf (double sampleRate, double freq, double gainDb);
        inline float process (float in)
        {
            const double x0 = in;
            const double y0 = b0 * x0 + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2;
            x2 = x1; x1 = x0; y2 = y1; y1 = y0;
            return (float) y0;
        }
    };

    void applyDirectionNow (float azDeg, float elDeg, float distanceMetres);
    float firAt (const float* coeffs, int len, int newestOffset) const;

    static constexpr int kHistorySize = 2048;        // power of two
    static constexpr int kHistoryMask = kHistorySize - 1;
    static constexpr int kMaxLen      = HrirData::kMaxHrirLength;

    const HrirData* hrir = nullptr;
    double sampleRate = 48000.0;

    std::array<float, kHistorySize> history {};
    int writePos = 0;

    // Two filter slots for crossfading.
    std::array<float, kMaxLen> curL {}, curR {};
    std::array<float, kMaxLen> tgtL {}, tgtR {};
    int curLen = 0, tgtLen = 0;

    int   xfadeLen = 0;      // total samples in the crossfade
    int   xfadePos = 0;      // 0..xfadeLen ; when >= xfadeLen not fading
    bool  haveCurrent = false;

    // Requested direction (written by setDirection, consumed in process()).
    std::atomic<int> dirtyDir { 0 };
    float reqAz = 0, reqEl = 0, reqDist = 1.5f;

    // Per-ear post shelves (near-field bass emphasis).
    Biquad shelfL, shelfR;

    float proximity = 0.35f;
    float lastProx  = -1.0f;
    bool  autoGain  = true;
    float wetTarget = 1.0f, wetCurrent = 1.0f;

    int lastIndex = -1;

    JUCE_LEAK_DETECTOR (BinauralEngine)
};
