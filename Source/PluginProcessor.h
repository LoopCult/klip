#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include "ClipData.h"

class KlipProcessor : public juce::AudioProcessor
{
public:
    KlipProcessor();

    void prepareToPlay (double sampleRate, int blockSize) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "Klip"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    // the six clipping curves, all with slope 1 at the origin and a flat top at +-1
    static float shape (int type, float x);
    static constexpr double viewMs[4] = { 10.0, 25.0, 50.0, 100.0 };            // view choices 0..3
    static constexpr double barFractions[5] = { 0.25, 0.5, 1.0, 2.0, 4.0 };      // view choices 4..8, in bars

    void resetAllToDefaults();                             // the Init button: every parameter back to its default

    float takeMeter (int i) { return data.meter[i].exchange (0.0f, std::memory_order_relaxed); }

    juce::AudioProcessorValueTreeState apvts;
    klip::ClipData data;
    std::atomic<int> editorWidth { 860 };

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    void setOversampling (int idx);

    std::atomic<float> *pIn, *pCeil, *pOut, *pLink, *pType, *pOs, *pMix, *pBypass, *pView;
    double freeQ = 0.0;                    // own clock (quarter notes) while the host is stopped
    int curCol = 0;
    std::vector<float> preMono;

    double sr = 48000.0;
    int maxBlock = 512;
    std::unique_ptr<juce::dsp::Oversampling<float>> os[4];     // [0] unused (off), 1..3 = 2x, 4x, 8x
    int curOs = 0, latency = 0;

    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> sIn, sOut, sCeil, sMix, sByp;
    juce::AudioBuffer<float> work, dryBuf;
    int dryPos = 0;
    std::vector<float> gInArr, ceilArr;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (KlipProcessor)
};
