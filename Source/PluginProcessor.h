#pragma once

#include "JuceIncludes.h"
#include "HrirData.h"
#include "BinauralEngine.h"

class NearFieldBinauralProcessor : public juce::AudioProcessor
{
public:
    NearFieldBinauralProcessor();
    ~NearFieldBinauralProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi()  const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.05; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    // --- HRTF management (called from the editor / message thread) ---
    bool loadHrirFile (const juce::File& file, juce::String& errorOut);
    bool loadSofaFile (const juce::File& file, juce::String& errorOut);
    bool loadSofaFolder (const juce::File& dir, juce::String& errorOut);
    bool loadHrtfPath (const juce::File& fileOrDir, juce::String& errorOut); // dispatch by type
    void useSyntheticHrtf();
    juce::String getHrtfName() const { return hrtfName; }
    juce::File   getLoadedHrirFile() const { return loadedFile; }

    // Measured source distances (metres) of the active HRTF set, for the UI.
    juce::Array<float> getMeasuredDistances() const
    {
        juce::Array<float> a;
        if (hrtf != nullptr)
            for (float d : hrtf->getDistances())
                a.add (d);
        return a;
    }

    juce::AudioProcessorValueTreeState apvts;

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    void swapHrtf (std::unique_ptr<HrirData> newData, const juce::File& file);

    std::unique_ptr<HrirData> hrtf;      // active set (owned)
    BinauralEngine engine;

    juce::AudioBuffer<float> monoBuffer;
    juce::SmoothedValue<float> inGainSm;   // per-sample Input Gain glide
    juce::String hrtfName { "Synthetic (spherical head)" };
    juce::File   loadedFile;
    double currentSampleRate = 48000.0;

    std::atomic<float>* pAz   = nullptr;
    std::atomic<float>* pEl   = nullptr;
    std::atomic<float>* pDist = nullptr;
    std::atomic<float>* pProx = nullptr;
    std::atomic<float>* pWet  = nullptr;
    std::atomic<float>* pIn   = nullptr;
    std::atomic<float>* pAuto = nullptr;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (NearFieldBinauralProcessor)
};
