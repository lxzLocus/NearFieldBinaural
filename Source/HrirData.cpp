#include "HrirData.h"
#include <cmath>
#include <algorithm>

#include "mysofa.h"   // native SOFA reader (libmysofa)

namespace
{
    constexpr float kPi = 3.14159265358979323846f;

    inline void sphToXyz (float azDeg, float elDeg, float& x, float& y, float& z)
    {
        const float a = azDeg * kPi / 180.0f;
        const float e = elDeg * kPi / 180.0f;
        const float ce = std::cos (e);
        x = ce * std::cos (a);   // front
        y = ce * std::sin (a);   // left
        z = std::sin (e);        // up
    }
}

void HrirData::rebuildDirVectors()
{
    for (auto& d : dirs)
        sphToXyz (d.az, d.el, d.x, d.y, d.z);
}

void HrirData::computeDistances()
{
    distances.clear();
    for (const auto& d : dirs)
    {
        const float r = std::round (d.r * 1000.0f) / 1000.0f;   // mm precision
        bool found = false;
        for (float e : distances) if (std::abs (e - r) < 1e-3f) { found = true; break; }
        if (! found) distances.push_back (r);
    }
    std::sort (distances.begin(), distances.end());
}

//==============================================================================
int HrirData::findNearest (float azDeg, float elDeg, float distMetres) const
{
    if (numMeasurements == 0)
        return -1;

    // 1) nearest measured distance layer.
    float dStar = distances.empty() ? refDistance : distances[0];
    float bestDd = std::abs (dStar - distMetres);
    for (float d : distances)
    {
        const float dd = std::abs (d - distMetres);
        if (dd < bestDd) { bestDd = dd; dStar = d; }
    }

    // 2) nearest direction within that layer.
    float qx, qy, qz;
    sphToXyz (azDeg, elDeg, qx, qy, qz);

    int   best = -1;
    float bestDot = -2.0f;
    for (int i = 0; i < numMeasurements; ++i)
    {
        const auto& d = dirs[(size_t) i];
        if (std::abs (d.r - dStar) > 1.5e-3f) continue;   // wrong distance layer
        const float dot = d.x * qx + d.y * qy + d.z * qz;
        if (dot > bestDot) { bestDot = dot; best = i; }
    }

    if (best < 0)   // fallback: ignore distance
    {
        bestDot = -2.0f;
        for (int i = 0; i < numMeasurements; ++i)
        {
            const auto& d = dirs[(size_t) i];
            const float dot = d.x * qx + d.y * qy + d.z * qz;
            if (dot > bestDot) { bestDot = dot; best = i; }
        }
    }
    return best;
}

//==============================================================================
int HrirData::fillHrir (int index, int ear, double hostSampleRate,
                        float* dst, int dstCapacity) const
{
    if (index < 0 || index >= numMeasurements || dstCapacity <= 0)
        return 0;

    const float* src = (ear == 0 ? left.data() : right.data())
                        + (size_t) index * (size_t) hrirLen;

    const double ratio = hostSampleRate / srcSampleRate;

    if (std::abs (ratio - 1.0) < 1e-6)
    {
        const int n = juce::jmin (hrirLen, dstCapacity);
        for (int i = 0; i < n; ++i) dst[i] = src[i];
        return n;
    }

    // Linear resample to host rate.
    const int outLen = juce::jmin ((int) std::ceil (hrirLen * ratio), dstCapacity);
    for (int i = 0; i < outLen; ++i)
    {
        const double srcPos = i / ratio;
        const int    i0 = (int) srcPos;
        const double f  = srcPos - i0;
        const float  a  = (i0     < hrirLen) ? src[i0]     : 0.0f;
        const float  b  = (i0 + 1 < hrirLen) ? src[i0 + 1] : 0.0f;
        dst[i] = (float) (a + (b - a) * f);
    }
    return outLen;
}

//==============================================================================
void HrirData::generateSynthetic (double sampleRate)
{
    synthetic     = true;
    srcSampleRate = sampleRate;
    refDistance   = 1.5f;
    name          = "Synthetic (spherical head)";

    // Grid: azimuth every 5 deg, elevation every 10 deg from -40..+80.
    std::vector<std::pair<float,float>> grid;
    for (int el = -40; el <= 80; el += 10)
        for (int az = 0; az < 360; az += 5)
            grid.emplace_back ((float) az, (float) el);

    numMeasurements = (int) grid.size();
    hrirLen         = 256;
    dirs.resize ((size_t) numMeasurements);
    left .assign ((size_t) numMeasurements * hrirLen, 0.0f);
    right.assign ((size_t) numMeasurements * hrirLen, 0.0f);

    const float a  = 0.0875f;   // head radius (m)
    const float c  = 343.0f;    // speed of sound (m/s)
    const float sr = (float) sampleRate;

    // Common propagation delay so ITD fits inside the buffer with headroom.
    const float baseDelay = 24.0f; // samples

    for (int m = 0; m < numMeasurements; ++m)
    {
        const float azDeg = grid[(size_t) m].first;
        const float elDeg = grid[(size_t) m].second;

        auto& d = dirs[(size_t) m];
        d.az = azDeg; d.el = elDeg; d.r = refDistance;
        sphToXyz (azDeg, elDeg, d.x, d.y, d.z);

        for (int ear = 0; ear < 2; ++ear)
        {
            // Ear axis: left = +y, right = -y.
            const float earY = (ear == 0 ? +1.0f : -1.0f);
            const float cosE = d.y * earY;               // 1 = source at this ear
            const float angle = std::acos (juce::jlimit (-1.0f, 1.0f, cosE));

            // Woodworth spherical-head ITD (per-ear path delay).
            const float delaySec = (a / c) * (1.0f - std::cos (angle));
            const float delaySmp = baseDelay + delaySec * sr;

            // Head-shadow: contralateral ear is low-passed more; ipsilateral
            // gets a small gain boost. cosE in [-1,1].
            const float fc   = juce::jmap (cosE, -1.0f, 1.0f, 1200.0f, 16000.0f);
            const float gain = juce::Decibels::decibelsToGain (cosE * 3.0f);

            float* h = (ear == 0 ? left.data() : right.data())
                        + (size_t) m * (size_t) hrirLen;

            // Fractional-delay impulse (linear interpolation).
            const int   i0   = (int) delaySmp;
            const float frac = delaySmp - i0;
            if (i0     >= 0 && i0     < hrirLen) h[i0]     += gain * (1.0f - frac);
            if (i0 + 1 >= 0 && i0 + 1 < hrirLen) h[i0 + 1] += gain * frac;

            // One-pole low-pass (head shadow).
            const float alpha = 1.0f - std::exp (-2.0f * kPi * fc / sr);
            float y = 0.0f;
            for (int n = 0; n < hrirLen; ++n)
            {
                y += alpha * (h[n] - y);
                h[n] = y;
            }
        }
    }

    computeDistances();
}

//==============================================================================
bool HrirData::loadFromFile (const juce::File& file, juce::String& errorOut)
{
    juce::FileInputStream in (file);
    if (! in.openedOk())
    {
        errorOut = "Could not open file: " + file.getFullPathName();
        return false;
    }

    char magic[4] = {};
    in.read (magic, 4);
    if (std::memcmp (magic, "HRIR", 4) != 0)
    {
        errorOut = "Not a .hrir file (bad magic).";
        return false;
    }

    const auto version = (uint32_t) in.readInt();
    const auto sr      = (uint32_t) in.readInt();
    const auto num     = (uint32_t) in.readInt();
    const auto len     = (uint32_t) in.readInt();
    const float ref    = in.readFloat();

    if (version != 1 || num == 0 || len == 0 || len > (uint32_t) kMaxHrirLength)
    {
        errorOut = "Unsupported .hrir header (version/size out of range).";
        return false;
    }

    std::vector<Dir>   newDirs ((size_t) num);
    std::vector<float> newLeft ((size_t) num * len);
    std::vector<float> newRight((size_t) num * len);

    for (uint32_t m = 0; m < num; ++m)
    {
        Dir d;
        d.az = in.readFloat();
        d.el = in.readFloat();
        d.r  = in.readFloat();
        sphToXyz (d.az, d.el, d.x, d.y, d.z);
        newDirs[(size_t) m] = d;

        float* l = newLeft .data() + (size_t) m * len;
        float* r = newRight.data() + (size_t) m * len;
        for (uint32_t i = 0; i < len; ++i) l[i] = in.readFloat();
        for (uint32_t i = 0; i < len; ++i) r[i] = in.readFloat();

        if (in.isExhausted() && m + 1 < num)
        {
            errorOut = "File truncated while reading measurements.";
            return false;
        }
    }

    // Commit.
    dirs            = std::move (newDirs);
    left            = std::move (newLeft);
    right           = std::move (newRight);
    numMeasurements = (int) num;
    hrirLen         = (int) len;
    srcSampleRate   = (double) sr;
    refDistance     = ref > 0.05f ? ref : 1.5f;
    synthetic       = false;
    name            = file.getFileNameWithoutExtension();
    computeDistances();
    return true;
}

//==============================================================================
bool HrirData::loadSofaFiles (const juce::Array<juce::File>& files,
                              const juce::String& displayName, juce::String& errorOut)
{
    if (files.isEmpty())
    {
        errorOut = "No .sofa files found.";
        return false;
    }

    std::vector<Dir>   newDirs;
    std::vector<float> newLeft, newRight;
    int    len = 0;
    double sr  = 0.0;

    for (const auto& f : files)
    {
        int err = 0;
        MYSOFA_HRTF* h = mysofa_load (f.getFullPathName().toRawUTF8(), &err);
        if (h == nullptr || err != MYSOFA_OK)
        {
            if (h != nullptr) mysofa_free (h);
            errorOut = "Could not read " + f.getFileName() + " (libmysofa error "
                       + juce::String (err) + ").";
            return false;
        }

        const unsigned M = h->M, N = h->N, R = h->R, C = h->C;
        if (M == 0 || N == 0 || R < 2 || C < 3
            || h->DataIR.values == nullptr || h->SourcePosition.values == nullptr)
        {
            mysofa_free (h);
            errorOut = f.getFileName() + ": unexpected SOFA layout (need R>=2, C>=3).";
            return false;
        }

        mysofa_tospherical (h);   // SourcePosition -> az(deg), el(deg), r(m)

        const double thisSr = (h->DataSamplingRate.values != nullptr)
                                ? (double) h->DataSamplingRate.values[0] : 48000.0;
        if (sr == 0.0)  { sr = thisSr; len = juce::jmin ((int) N, kMaxHrirLength); }
        else if (std::abs (sr - thisSr) > 1.0)
        {
            mysofa_free (h);
            errorOut = "Mixed sample rates across .sofa files are not supported.";
            return false;
        }

        newDirs.reserve (newDirs.size() + M);
        for (unsigned m = 0; m < M; ++m)
        {
            Dir d;
            d.az = h->SourcePosition.values[m * C + 0];
            d.el = h->SourcePosition.values[m * C + 1];
            d.r  = h->SourcePosition.values[m * C + 2];
            sphToXyz (d.az, d.el, d.x, d.y, d.z);
            newDirs.push_back (d);

            const float* ir = h->DataIR.values + (size_t) m * R * N;
            const float* L  = ir;             // receiver 0
            const float* Rr = ir + N;         // receiver 1
            for (int i = 0; i < len; ++i) newLeft .push_back (i < (int) N ? L[i]  : 0.0f);
            for (int i = 0; i < len; ++i) newRight.push_back (i < (int) N ? Rr[i] : 0.0f);
        }

        mysofa_free (h);
    }

    // Global peak normalise to ~0.98 (keeps relative levels between distances).
    float peak = 1e-9f;
    for (float v : newLeft)  peak = juce::jmax (peak, std::abs (v));
    for (float v : newRight) peak = juce::jmax (peak, std::abs (v));
    const float scale = 0.98f / peak;
    for (auto& v : newLeft)  v *= scale;
    for (auto& v : newRight) v *= scale;

    // Commit.
    dirs            = std::move (newDirs);
    left            = std::move (newLeft);
    right           = std::move (newRight);
    numMeasurements = (int) dirs.size();
    hrirLen         = len;
    srcSampleRate   = sr;
    synthetic       = false;
    name            = displayName;
    computeDistances();
    refDistance     = distances.empty() ? 1.0f : distances[distances.size() / 2];
    return numMeasurements > 0;
}

bool HrirData::loadSofaFile (const juce::File& file, juce::String& errorOut)
{
    juce::Array<juce::File> f;
    f.add (file);
    return loadSofaFiles (f, file.getFileNameWithoutExtension(), errorOut);
}

bool HrirData::loadSofaFolder (const juce::File& dir, juce::String& errorOut)
{
    auto files = dir.findChildFiles (juce::File::findFiles, false, "*.sofa");
    files.sort();
    if (files.isEmpty())
    {
        errorOut = "No .sofa files in " + dir.getFullPathName();
        return false;
    }
    return loadSofaFiles (files, dir.getFileName(), errorOut);
}
