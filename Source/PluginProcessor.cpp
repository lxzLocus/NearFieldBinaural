#include "PluginProcessor.h"
#include "PluginEditor.h"

//==============================================================================
juce::AudioProcessorValueTreeState::ParameterLayout
NearFieldBinauralProcessor::createLayout()
{
    using P = juce::AudioParameterFloat;
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> params;

    // Range extends to +/-360 so you can automate a continuous sweep around the
    // back (e.g. right -90 -> -180 -> -270 left) without the +/-180 wrap folding
    // the interpolation through the front. Direction is periodic, so -270 sounds
    // and displays as +90 (left).
    params.push_back (std::make_unique<P> (
        juce::ParameterID { "az", 1 }, "Azimuth",
        juce::NormalisableRange<float> (-360.0f, 360.0f, 0.1f), 0.0f,
        juce::AudioParameterFloatAttributes().withLabel (juce::String::fromUTF8 ("°"))));

    params.push_back (std::make_unique<P> (
        juce::ParameterID { "el", 1 }, "Elevation",
        juce::NormalisableRange<float> (-40.0f, 90.0f, 0.1f), 0.0f,
        juce::AudioParameterFloatAttributes().withLabel (juce::String::fromUTF8 ("°"))));

    params.push_back (std::make_unique<P> (
        juce::ParameterID { "dist", 1 }, "Distance",
        juce::NormalisableRange<float> (0.05f, 5.0f, 0.005f, 0.35f), 1.0f,
        juce::AudioParameterFloatAttributes().withLabel (" m")));

    params.push_back (std::make_unique<P> (
        juce::ParameterID { "prox", 1 }, "Proximity",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.001f), 0.35f));

    params.push_back (std::make_unique<P> (
        juce::ParameterID { "wet", 1 }, "Wet",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.001f), 1.0f));

    params.push_back (std::make_unique<P> (
        juce::ParameterID { "ingain", 1 }, "Input Gain",
        juce::NormalisableRange<float> (-24.0f, 12.0f, 0.1f), 0.0f,
        juce::AudioParameterFloatAttributes().withLabel (" dB")));

    params.push_back (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { "autogain", 1 }, "Auto Gain", true));

    return { params.begin(), params.end() };
}

//==============================================================================
NearFieldBinauralProcessor::NearFieldBinauralProcessor()
    : AudioProcessor (BusesProperties()
        .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
        .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "PARAMS", createLayout())
{
    pAz   = apvts.getRawParameterValue ("az");
    pEl   = apvts.getRawParameterValue ("el");
    pDist = apvts.getRawParameterValue ("dist");
    pProx = apvts.getRawParameterValue ("prox");
    pWet  = apvts.getRawParameterValue ("wet");
    pIn   = apvts.getRawParameterValue ("ingain");
    pAuto = apvts.getRawParameterValue ("autogain");

    hrtf = std::make_unique<HrirData>();
}

//==============================================================================
bool NearFieldBinauralProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    const auto in  = layouts.getMainInputChannelSet();

    if (out != juce::AudioChannelSet::stereo())
        return false;
    if (in != juce::AudioChannelSet::mono() && in != juce::AudioChannelSet::stereo())
        return false;
    return true;
}

void NearFieldBinauralProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    currentSampleRate = sampleRate;
    engine.prepare (sampleRate, samplesPerBlock);
    monoBuffer.setSize (1, samplesPerBlock, false, false, true);
    inGainSm.reset (sampleRate, 0.02);
    inGainSm.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (pIn->load()));

    // HRIRs are stored at their native rate and resampled per-direction by the
    // engine, so we don't rebuild loaded sets on a sample-rate change. Only make
    // sure there is a valid set; (re)generate the synthetic one at the host rate.
    if (hrtf == nullptr)
        hrtf = std::make_unique<HrirData>();
    if (! hrtf->isValid() || hrtf->isSynthetic())
    {
        hrtf->generateSynthetic (sampleRate);
        hrtfName = hrtf->getName();
    }

    engine.setHrirData (hrtf.get());
}

//==============================================================================
void NearFieldBinauralProcessor::processBlock (juce::AudioBuffer<float>& buffer,
                                               juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const int numSamples = buffer.getNumSamples();
    const int numIn      = getTotalNumInputChannels();

    // Downmix input to mono, apply input gain.
    monoBuffer.setSize (1, numSamples, false, false, true);
    float* mono = monoBuffer.getWritePointer (0);
    inGainSm.setTargetValue (juce::Decibels::decibelsToGain (pIn->load()));

    if (numIn >= 2)
    {
        const float* l = buffer.getReadPointer (0);
        const float* r = buffer.getReadPointer (1);
        for (int i = 0; i < numSamples; ++i)
            mono[i] = 0.5f * (l[i] + r[i]) * inGainSm.getNextValue();
    }
    else if (numIn == 1)
    {
        const float* l = buffer.getReadPointer (0);
        for (int i = 0; i < numSamples; ++i)
            mono[i] = l[i] * inGainSm.getNextValue();
    }
    else
    {
        buffer.clear();
        return;
    }

    engine.setAutoGain (pAuto->load() > 0.5f);
    engine.setProximity (pProx->load());
    engine.setWet (pWet->load());
    engine.setDirection (pAz->load(), pEl->load(), pDist->load());

    // Ensure we have two output channels to write to.
    if (buffer.getNumChannels() < 2)
    {
        // Mono-out host: still render, collapse to the single channel.
        std::vector<float> tmpL (numSamples), tmpR (numSamples);
        engine.process (mono, tmpL.data(), tmpR.data(), numSamples);
        float* o = buffer.getWritePointer (0);
        for (int i = 0; i < numSamples; ++i) o[i] = 0.5f * (tmpL[i] + tmpR[i]);
        return;
    }

    engine.process (mono, buffer.getWritePointer (0), buffer.getWritePointer (1), numSamples);
}

//==============================================================================
juce::AudioProcessorEditor* NearFieldBinauralProcessor::createEditor()
{
    return new NearFieldBinauralEditor (*this);
}

//==============================================================================
void NearFieldBinauralProcessor::swapHrtf (std::unique_ptr<HrirData> newData,
                                           const juce::File& file)
{
    suspendProcessing (true);
    hrtf = std::move (newData);
    loadedFile = file;
    hrtfName   = hrtf->getName();
    engine.setHrirData (hrtf.get());
    suspendProcessing (false);
}

bool NearFieldBinauralProcessor::loadHrirFile (const juce::File& file, juce::String& errorOut)
{
    auto next = std::make_unique<HrirData>();
    if (! next->loadFromFile (file, errorOut))
        return false;
    swapHrtf (std::move (next), file);
    return true;
}

bool NearFieldBinauralProcessor::loadSofaFile (const juce::File& file, juce::String& errorOut)
{
    auto next = std::make_unique<HrirData>();
    if (! next->loadSofaFile (file, errorOut))
        return false;
    swapHrtf (std::move (next), file);
    return true;
}

bool NearFieldBinauralProcessor::loadSofaFolder (const juce::File& dir, juce::String& errorOut)
{
    auto next = std::make_unique<HrirData>();
    if (! next->loadSofaFolder (dir, errorOut))
        return false;
    swapHrtf (std::move (next), dir);
    return true;
}

bool NearFieldBinauralProcessor::loadHrtfPath (const juce::File& p, juce::String& errorOut)
{
    if (p.isDirectory())               return loadSofaFolder (p, errorOut);
    if (p.hasFileExtension ("sofa"))   return loadSofaFile (p, errorOut);
    if (p.hasFileExtension ("hrir"))   return loadHrirFile (p, errorOut);
    errorOut = "Unsupported HRTF path: " + p.getFullPathName();
    return false;
}

void NearFieldBinauralProcessor::useSyntheticHrtf()
{
    auto next = std::make_unique<HrirData>();
    next->generateSynthetic (currentSampleRate);
    swapHrtf (std::move (next), juce::File());
}

//==============================================================================
void NearFieldBinauralProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    auto state = apvts.copyState();
    state.setProperty ("hrirFile", loadedFile.getFullPathName(), nullptr);
    if (auto xml = state.createXml())
        copyXmlToBinary (*xml, dest);
}

void NearFieldBinauralProcessor::setStateInformation (const void* data, int size)
{
    if (auto xml = getXmlFromBinary (data, size))
    {
        auto tree = juce::ValueTree::fromXml (*xml);
        if (tree.isValid())
        {
            apvts.replaceState (tree);
            const auto path = tree.getProperty ("hrirFile").toString();
            if (path.isNotEmpty())
            {
                juce::File f (path);
                juce::String err;
                if (f.exists())
                    loadHrtfPath (f, err);
            }
        }
    }
}

//==============================================================================
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new NearFieldBinauralProcessor();
}
