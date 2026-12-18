#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_dsp/juce_dsp.h>
#include <vector>

class LevelMasterAudioProcessor : public juce::AudioProcessor
{
public:
    LevelMasterAudioProcessor();
    ~LevelMasterAudioProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "LevelMaster"; }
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

    juce::AudioProcessorValueTreeState apvts;

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    void applyMode (bool voice);
    void updateFilters (bool voice, float clarity);

    double fs = 44100.0;

    // --- Clarity EQ (por canal) ---
    juce::dsp::IIR::Filter<float> hp[2], mud[2], presence[2], air[2];
    int lastMode = -1;
    float lastClarity = -1.f;

    // --- Smoothing de ganancias de usuario ---
    juce::SmoothedValue<float> inGainSm, outGainSm;

    // --- Leveler ---
    float levEnv = 0.f;        // potencia suavizada
    float levGainDb = 0.f;     // ganancia actual del leveler (dB)
    float detCoef = 0.f, levUpCoef = 0.f, levDownCoef = 0.f;

    // --- Compresor ---
    float compEnv = 0.f;       // reduccion actual (dB, positiva)
    float compAtt = 0.f, compRel = 0.f;

    // --- Limitador con lookahead ---
    int lookahead = 2;
    int wIdx = 0;
    float limState = 1.f, limRelCoef = 0.f;
    double mSum = 0.0;
    std::vector<float> gRing, mRing, dRing[2];
};
