#include "PluginProcessor.h"
#include "PluginEditor.h"

constexpr double KlipProcessor::viewMs[4];
constexpr double KlipProcessor::barFractions[5];

juce::AudioProcessorValueTreeState::ParameterLayout KlipProcessor::createLayout()
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout l;
    auto db = [] (float lo, float hi) { return NormalisableRange<float> (lo, hi, 0.1f); };
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "gainIn", 1 }, "Input", db (-24.0f, 24.0f), 0.0f, AudioParameterFloatAttributes().withLabel ("dB")));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "ceiling", 1 }, "Ceiling", db (-24.0f, 0.0f), 0.0f, AudioParameterFloatAttributes().withLabel ("dB")));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "gainOut", 1 }, "Output", db (-24.0f, 24.0f), 0.0f, AudioParameterFloatAttributes().withLabel ("dB")));
    l.add (std::make_unique<AudioParameterBool> (ParameterID { "link", 1 }, "Link", false));
    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "type", 1 }, "Type", StringArray { "Hard", "Tanh", "Atan", "Cubic", "Sine", "Fold" }, 0));
    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "os", 1 }, "Oversampling", StringArray { "Off", "2x", "4x", "8x" }, 0));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "mix", 1 }, "Mix", NormalisableRange<float> (0.0f, 100.0f, 1.0f), 100.0f, AudioParameterFloatAttributes().withLabel ("%")));
    l.add (std::make_unique<AudioParameterBool> (ParameterID { "bypass", 1 }, "Bypass", false));
    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "view", 1 }, "View", StringArray { "10 ms", "25 ms", "50 ms", "100 ms", "1/4 bar", "1/2 bar", "1 bar", "2 bars", "4 bars" }, 4));
    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "headroom", 1 }, "Headroom", StringArray { "0 dB", "+3 dB", "+6 dB", "+9 dB", "+12 dB" }, 0));
    l.add (std::make_unique<AudioParameterBool> (ParameterID { "freeze", 1 }, "Freeze", false));
    return l;
}

KlipProcessor::KlipProcessor()
    : AudioProcessor (BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo(), true)
                                       .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "STATE", createLayout())
{
    pIn = apvts.getRawParameterValue ("gainIn");
    pCeil = apvts.getRawParameterValue ("ceiling");
    pOut = apvts.getRawParameterValue ("gainOut");
    pLink = apvts.getRawParameterValue ("link");
    pType = apvts.getRawParameterValue ("type");
    pOs = apvts.getRawParameterValue ("os");
    pMix = apvts.getRawParameterValue ("mix");
    pBypass = apvts.getRawParameterValue ("bypass");
    pView = apvts.getRawParameterValue ("view");
}

void KlipProcessor::resetAllToDefaults()
{
    for (auto* prm : getParameters())
        if (auto* p = dynamic_cast<juce::RangedAudioParameter*> (prm))
        {
            p->beginChangeGesture();
            p->setValueNotifyingHost (p->getDefaultValue());
            p->endChangeGesture();
        }
}

bool KlipProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    const auto in = l.getMainInputChannelSet(), out = l.getMainOutputChannelSet();
    return in == out && (in == juce::AudioChannelSet::stereo() || in == juce::AudioChannelSet::mono());
}

float KlipProcessor::shape (int type, float x)
{
    switch (type)
    {
        case 0:  return juce::jlimit (-1.0f, 1.0f, x);                                          // hard clip
        case 1:  return std::tanh (x);                                                          // tanh
        case 2:  return 0.63661977f * std::atan (1.57079633f * x);                              // arctangent
        case 3:  { const float a = std::abs (x);                                                // cubic soft clip
                   return a >= 1.5f ? (x < 0.0f ? -1.0f : 1.0f) : x - 0.148148148f * x * x * x; }
        case 4:  return x >= 1.57079633f ? 1.0f : x <= -1.57079633f ? -1.0f : std::sin (x);     // sine
        default: return 0.63661977f * std::asin (std::sin (1.57079633f * x));                   // triangle wavefolder
    }
}

void KlipProcessor::prepareToPlay (double sampleRate, int blockSize)
{
    sr = sampleRate;
    maxBlock = juce::jmax (64, blockSize);
    data.sampleRate.store (sampleRate);
    for (int f = 1; f <= 3; ++f)
    {
        os[f] = std::make_unique<juce::dsp::Oversampling<float>> (2, (size_t) f,
                    juce::dsp::Oversampling<float>::filterHalfBandFIREquiripple, true, true);
        os[f]->initProcessing ((size_t) maxBlock);
    }
    work.setSize (2, maxBlock);
    dryBuf.setSize (2, 8192);
    dryBuf.clear();
    dryPos = 0;
    gInArr.assign ((size_t) maxBlock, 1.0f);
    ceilArr.assign ((size_t) maxBlock, 1.0f);
    preMono.assign ((size_t) maxBlock, 0.0f);
    freeQ = 0.0;

    for (auto* s : { &sIn, &sOut, &sCeil, &sMix, &sByp }) s->reset (sampleRate, 0.02);
    sIn.setCurrentAndTargetValue (juce::Decibels::decibelsToGain ((float) *pIn));
    sOut.setCurrentAndTargetValue (1.0f);
    sCeil.setCurrentAndTargetValue (juce::Decibels::decibelsToGain ((float) *pCeil));
    sMix.setCurrentAndTargetValue (*pMix / 100.0f);
    sByp.setCurrentAndTargetValue (*pBypass > 0.5f ? 0.0f : 1.0f);
    curOs = -1;
    setOversampling (juce::roundToInt (pOs->load()));
}

void KlipProcessor::setOversampling (int idx)
{
    idx = juce::jlimit (0, 3, idx);
    if (idx == curOs) return;
    curOs = idx;
    if (idx > 0) os[idx]->reset();
    latency = idx > 0 ? (int) std::lround (os[idx]->getLatencyInSamples()) : 0;
    latency = juce::jmin (latency, dryBuf.getNumSamples() - 1);
    setLatencySamples (latency);
}

void KlipProcessor::processBlock (juce::AudioBuffer<float>& buf, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const int total = buf.getNumSamples();
    const int chans = juce::jmin (2, buf.getNumChannels());
    if (total == 0 || chans == 0) return;

    setOversampling (juce::roundToInt (pOs->load()));
    const int type = juce::roundToInt (pType->load());
    const float inDb = pIn->load();
    const bool link = pLink->load() > 0.5f;
    const int factor = curOs > 0 ? (1 << curOs) : 1;

    // bar-synced views: position in the host's bar (or our own clock while the transport is stopped)
    double bpm = 120.0, ppq = 0.0, barQ = 4.0;
    bool havePpq = false;
    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition())
        {
            if (auto b = pos->getBpm()) bpm = juce::jmax (20.0, *b);
            if (auto sig = pos->getTimeSignature())
                barQ = (double) sig->numerator * 4.0 / (double) juce::jmax (1, sig->denominator);
            if (pos->getIsPlaying())
                if (auto q = pos->getPpqPosition()) { ppq = *q; havePpq = true; }
        }
    const double q0 = havePpq ? ppq : freeQ, qInc = bpm / (60.0 * sr);
    freeQ = q0 + (double) total * qInc;
    const int viewIdx = juce::jlimit (0, 8, juce::roundToInt (pView->load()));
    const bool syncView = viewIdx >= 4;
    const double winQ = syncView ? barFractions[viewIdx - 4] * barQ : 1.0;
    const int ringMaskN = dryBuf.getNumSamples();

    for (int start = 0; start < total; start += maxBlock)
    {
        const int n = juce::jmin (maxBlock, total - start);
        sIn.setTargetValue (juce::Decibels::decibelsToGain (inDb));
        sOut.setTargetValue (juce::Decibels::decibelsToGain (link ? -inDb : pOut->load()));
        sCeil.setTargetValue (juce::Decibels::decibelsToGain ((float) pCeil->load()));
        sMix.setTargetValue (pMix->load() / 100.0f);
        sByp.setTargetValue (pBypass->load() > 0.5f ? 0.0f : 1.0f);

        // 1. keep the untouched input for the dry path (delayed by the oversampling latency), apply input gain
        for (int c = 0; c < 2; ++c)
        {
            const float* src = buf.getReadPointer (juce::jmin (c, chans - 1)) + start;
            float* w = work.getWritePointer (c);
            float* d = dryBuf.getWritePointer (c);
            int p = dryPos;
            for (int i = 0; i < n; ++i)
            {
                d[p] = src[i];
                w[i] = src[i];
                p = (p + 1) % ringMaskN;
            }
        }
        for (int i = 0; i < n; ++i)
        {
            const float gi = sIn.getNextValue();
            gInArr[(size_t) i] = gi;
            ceilArr[(size_t) i] = sCeil.getNextValue();
            work.getWritePointer (0)[i] *= gi;
            work.getWritePointer (1)[i] *= gi;
        }

        // scope (before) and input meters
        uint32_t w = data.write.load (std::memory_order_relaxed);
        float inPk[2] = { 0.0f, 0.0f };
        for (int i = 0; i < n; ++i)
        {
            const float a = work.getReadPointer (0)[i], b = work.getReadPointer (1)[i];
            inPk[0] = juce::jmax (inPk[0], std::abs (a)); inPk[1] = juce::jmax (inPk[1], std::abs (b));
            preMono[(size_t) i] = 0.5f * (a + b);
            data.ring[0][(w + (uint32_t) i) & klip::ringMask].store (0.5f * (a + b), std::memory_order_relaxed);
        }

        // 2. the clipper, on the oversampled signal
        juce::dsp::AudioBlock<float> block (work);
        auto sub = block.getSubBlock (0, (size_t) n);
        auto clipBlock = [&] (juce::dsp::AudioBlock<float>& b, int mult)
        {
            for (size_t c = 0; c < b.getNumChannels(); ++c)
            {
                float* x = b.getChannelPointer (c);
                for (size_t j = 0; j < b.getNumSamples(); ++j)
                {
                    const float ceil = ceilArr[juce::jmin ((size_t) n - 1, j / (size_t) mult)];
                    x[j] = ceil * shape (type, x[j] / ceil);
                }
            }
        };
        if (curOs > 0)
        {
            auto up = os[curOs]->processSamplesUp (sub);
            clipBlock (up, factor);
            os[curOs]->processSamplesDown (sub);
        }
        else
            clipBlock (sub, 1);

        // 3. mix, output gain, bypass; read the delayed dry signal
        float outPk[2] = { 0.0f, 0.0f };
        for (int i = 0; i < n; ++i)
        {
            const float mix = sMix.getNextValue(), g = sOut.getNextValue(), act = sByp.getNextValue();
            const int rp = ((dryPos + i - latency) % ringMaskN + ringMaskN) % ringMaskN;
            float mono = 0.0f;
            for (int c = 0; c < 2; ++c)
            {
                const float dry = dryBuf.getReadPointer (c)[rp];
                const float wet = work.getReadPointer (c)[i];
                const float mixed = dry * gInArr[(size_t) i] * (1.0f - mix) + wet * mix;
                const float y = dry * (1.0f - act) + mixed * g * act;
                mono += 0.5f * y;
                if (c < chans)
                {
                    buf.getWritePointer (c)[start + i] = y;
                    outPk[c] = juce::jmax (outPk[c], std::abs (y));
                }
            }
            data.ring[1][(w + (uint32_t) i) & klip::ringMask].store (mono, std::memory_order_relaxed);

            if (syncView)
            {
                double ph = std::fmod (q0 + (double) (start + i) * qInc, winQ) / winQ;
                if (ph < 0.0) ph += 1.0;
                const int col = juce::jlimit (0, klip::numCols - 1, (int) (ph * klip::numCols));
                const float v[2] = { preMono[(size_t) i], mono };
                const bool fresh = col != curCol;
                curCol = col;
                for (int c = 0; c < 2; ++c)
                {
                    const float lo = fresh ? v[c] : juce::jmin (v[c], data.colMin[c][col].load (std::memory_order_relaxed));
                    const float hi = fresh ? v[c] : juce::jmax (v[c], data.colMax[c][col].load (std::memory_order_relaxed));
                    data.colMin[c][col].store (lo, std::memory_order_relaxed);
                    data.colMax[c][col].store (hi, std::memory_order_relaxed);
                }
            }
        }
        dryPos = (dryPos + n) % ringMaskN;
        data.write.store (w + (uint32_t) n, std::memory_order_release);

        for (int c = 0; c < 2; ++c)
        {
            auto raise = [] (std::atomic<float>& a, float v) { if (v > a.load (std::memory_order_relaxed)) a.store (v, std::memory_order_relaxed); };
            raise (data.meter[c], inPk[c]);
            raise (data.meter[2 + c], outPk[c]);
        }
    }
}

juce::AudioProcessorEditor* KlipProcessor::createEditor() { return new KlipEditor (*this); }

void KlipProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    auto state = apvts.copyState();
    state.setProperty ("uiWidth", editorWidth.load(), nullptr);
    if (auto xml = state.createXml())
        copyXmlToBinary (*xml, dest);
}

void KlipProcessor::setStateInformation (const void* d, int size)
{
    if (auto xml = getXmlFromBinary (d, size))
    {
        auto state = juce::ValueTree::fromXml (*xml);
        if (state.isValid())
        {
            apvts.replaceState (state);
            if (state.hasProperty ("uiWidth"))
                editorWidth = (int) state.getProperty ("uiWidth");
        }
    }
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new KlipProcessor(); }
