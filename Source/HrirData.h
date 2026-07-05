#pragma once

#include "JuceIncludes.h"
#include <vector>

/**
    Holds a set of head-related impulse responses (HRIRs) for many directions.

    Data can come from two places:
      1) A ".hrir" binary file produced by tools/sofa2hrir.py from a real
         measured SOFA set (e.g. the Neumann KU100 dummy head from SADIE II).
      2) A synthetic spherical-head model generated at runtime, so the plugin
         is usable immediately without any external data.

    Directions use the SOFA-style spherical convention:
      azimuth   : degrees, 0 = front, +90 = left, 180 = behind, -90/270 = right
      elevation : degrees, 0 = ear level, +90 = above, -90 = below
*/
class HrirData
{
public:
    HrirData() = default;

    // Build an internal synthetic HRTF set (Woodworth ITD + head-shadow LP).
    void generateSynthetic (double sampleRate);

    // Load a ".hrir" file. Returns true on success (leaves current data intact
    // on failure). Thread: call from the message thread, not the audio thread.
    bool loadFromFile (const juce::File& file, juce::String& errorOut);

    // Load a single ".sofa" file natively (via libmysofa).
    bool loadSofaFile (const juce::File& file, juce::String& errorOut);

    // Load every ".sofa" in a folder and merge them into one set. Use this for
    // the KU100 near-field data, which ships as one file per source distance.
    bool loadSofaFolder (const juce::File& dir, juce::String& errorOut);

    bool  isValid()      const noexcept { return numMeasurements > 0; }
    bool  isSynthetic()  const noexcept { return synthetic; }
    double getSampleRate() const noexcept { return srcSampleRate; }
    float getRefDistance() const noexcept { return refDistance; }
    int   getNumMeasurements() const noexcept { return numMeasurements; }
    const juce::String& getName() const noexcept { return name; }

    // True when the set holds more than one source distance (a near-field set
    // like the TH Koln KU100 NF data). In that case distance selection uses the
    // real measured near-field HRIRs instead of the synthetic proximity model.
    bool isNearField()    const noexcept { return distances.size() > 1; }
    int  getNumDistances() const noexcept { return (int) distances.size(); }
    const std::vector<float>& getDistances() const noexcept { return distances; }
    float getMinDistance() const noexcept { return distances.empty() ? refDistance : distances.front(); }
    float getMaxDistance() const noexcept { return distances.empty() ? refDistance : distances.back(); }

    // Nearest measured measurement to (az,el,distance). Picks the nearest
    // measured distance layer, then the nearest direction in it. Returns index.
    int findNearest (float azDeg, float elDeg, float distMetres) const;

    // Fill dst (already sized >= outLen) with the HRIR for one ear at the given
    // measurement index, resampled to hostSampleRate. Returns the length used.
    //   ear: 0 = left, 1 = right.
    int fillHrir (int index, int ear, double hostSampleRate,
                  float* dst, int dstCapacity) const;

    static constexpr int kMaxHrirLength = 1024; // resampled cap

private:
    void rebuildDirVectors();
    void computeDistances();
    bool loadSofaFiles (const juce::Array<juce::File>& files,
                        const juce::String& displayName, juce::String& errorOut);

    struct Dir { float az, el, r, x, y, z; };

    std::vector<Dir>   dirs;              // one per measurement
    std::vector<float> distances;        // unique measured source distances, sorted
    std::vector<float> left;             // numMeasurements * hrirLen, interleaved by measurement
    std::vector<float> right;
    int    hrirLen         = 0;
    int    numMeasurements = 0;
    double srcSampleRate   = 48000.0;
    float  refDistance     = 1.5f;       // metres the set was measured at
    bool   synthetic       = false;
    juce::String name      = "(none)";

    JUCE_LEAK_DETECTOR (HrirData)
};
