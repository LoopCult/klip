#pragma once
#include "PluginProcessor.h"

class KlipLook;
class ScopeView;
class MeterView;
class SegmentedChoice;
class StepChoice;
class LinkBracket;
class ValueEdit;

class KlipEditor : public juce::AudioProcessorEditor
{
public:
    explicit KlipEditor (KlipProcessor&);
    ~KlipEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    void refreshForTest();

private:
    using SliderAtt = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ButtonAtt = juce::AudioProcessorValueTreeState::ButtonAttachment;

    void syncLink();
    bool linkOn = false;
    float inVal = 0.0f;

    KlipProcessor& proc;
    std::unique_ptr<KlipLook> look;
    std::unique_ptr<ScopeView> scope;
    std::unique_ptr<MeterView> meters;
    std::unique_ptr<juce::Component> logoLink;
    std::unique_ptr<StepChoice> viewSel;
    std::unique_ptr<LinkBracket> linkBracket;
    std::unique_ptr<SegmentedChoice> typeSel, osSel;
    std::unique_ptr<juce::ParameterAttachment> inAtt, linkAtt;
    std::unique_ptr<juce::ResizableCornerComponent> corner;

    static constexpr int numKnobs = 4;                  // input, output, ceiling, mix
    juce::Slider knob[numKnobs];
    std::unique_ptr<SliderAtt> knobAtt[numKnobs];
    std::unique_ptr<ValueEdit> valueEdit[numKnobs];       // double-click the number under a knob to type an exact value
    juce::Rectangle<int> meterPanel, block;
    static constexpr int knobX[numKnobs] = { 88, 196, 320, 428 };

    juce::ToggleButton bypassBtn, freezeBtn, initBtn;
    std::unique_ptr<ButtonAtt> bypassAtt, freezeAtt;
    juce::Image logo;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (KlipEditor)
};
