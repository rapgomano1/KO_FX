#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_dsp/juce_dsp.h>

struct KoProcessor : juce::AudioProcessor
{
    KoProcessor();
    void prepareToPlay (double, int) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "KO FX"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 5.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;
    juce::AudioProcessorParameter* getBypassParameter() const override { return apvts.getParameter ("bypass"); }

    // Patron: 8 pasos, 0-7 = forward, 8-15 = reverse
    std::array<std::atomic<int>, 8> pattern;
    using Pattern = std::array<int, 8>;
    Pattern getPattern() const;
    void setPattern (const Pattern&, bool remember = true);
    void undo(), redo(), generate();

    bool importFile (const juce::File&);
    void goLive();
    juce::AudioBuffer<float> copySource();
    bool writeWav (const juce::File&);

    juce::AudioProcessorValueTreeState apvts;

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout layout();
    float p (const char* id) const { return apvts.getRawParameterValue (id)->load(); }
    void renderChops (juce::AudioBuffer<float>&);
    void renderFx (juce::AudioBuffer<float>&);

    juce::SpinLock lock;
    juce::AudioBuffer<float> rec, src, dry;
    int srcLen = 0, maxLen = 0;
    bool imported = false;
    double sr = 44100.0, phase = 0.0, lastPos = 0.0;
    std::vector<Pattern> undoStack, redoStack;

    juce::dsp::StateVariableTPTFilter<float> filter;
    juce::dsp::Chorus<float> chorus;
    juce::dsp::Compressor<float> comp;
    juce::dsp::DelayLine<float> delay { 400000 };
    juce::dsp::Reverb reverb;
    juce::SmoothedValue<float> mix, gain, delayTime;
};
