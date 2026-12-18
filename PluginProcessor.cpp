#include "PluginProcessor.h"

namespace
{
    inline float dbToLin (float db) { return std::pow (10.f, db * 0.05f); }
    inline float linToDb (float lin) { return 20.f * std::log10 (lin); }
    inline float coefFor (float seconds, double fs)
    {
        return std::exp (-1.f / (float) (seconds * fs));
    }
}

//==============================================================================
juce::AudioProcessorValueTreeState::ParameterLayout LevelMasterAudioProcessor::createLayout()
{
    using namespace juce;
    using FA = AudioParameterFloatAttributes;
    std::vector<std::unique_ptr<RangedAudioParameter>> p;

    p.push_back (std::make_unique<AudioParameterChoice> (ParameterID { "mode", 1 }, "Modo",
                                                         StringArray { "Voz", "Mastering" }, 0));
    p.push_back (std::make_unique<AudioParameterBool> (ParameterID { "bypass", 1 }, "Bypass", false));

    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { "inGain", 1 }, "Entrada",
                 NormalisableRange<float> (-24.f, 24.f, 0.1f), 0.f, FA().withLabel ("dB")));

    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { "target", 1 }, "Nivel objetivo (RMS)",
                 NormalisableRange<float> (-30.f, -6.f, 0.1f), -18.f, FA().withLabel ("dB")));

    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { "levelAmt", 1 }, "Nivelador (cantidad)",
                 NormalisableRange<float> (0.f, 100.f, 1.f), 60.f, FA().withLabel ("%")));

    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { "compThresh", 1 }, "Compresor umbral",
                 NormalisableRange<float> (-40.f, 0.f, 0.1f), -18.f, FA().withLabel ("dB")));

    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { "compRatio", 1 }, "Compresor ratio",
                 NormalisableRange<float> (1.f, 10.f, 0.1f, 0.6f), 2.5f, FA().withLabel (":1")));

    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { "clarity", 1 }, "Nitidez",
                 NormalisableRange<float> (0.f, 100.f, 1.f), 40.f, FA().withLabel ("%")));

    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { "outGain", 1 }, "Volumen (empuje)",
                 NormalisableRange<float> (-12.f, 12.f, 0.1f), 0.f, FA().withLabel ("dB")));

    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { "ceiling", 1 }, "Techo limitador",
                 NormalisableRange<float> (-6.f, 0.f, 0.1f), -1.f, FA().withLabel ("dB")));

    return { p.begin(), p.end() };
}

//==============================================================================
LevelMasterAudioProcessor::LevelMasterAudioProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "PARAMS", createLayout())
{
}

bool LevelMasterAudioProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    const auto& out = l.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::mono() && out != juce::AudioChannelSet::stereo())
        return false;
    return out == l.getMainInputChannelSet();
}

juce::AudioProcessorEditor* LevelMasterAudioProcessor::createEditor()
{
    return new juce::GenericAudioProcessorEditor (*this);
}

//==============================================================================
void LevelMasterAudioProcessor::applyMode (bool voice)
{
    // Detector / nivelador
    detCoef      = coefFor (voice ? 0.30f : 0.80f, fs);
    levUpCoef    = coefFor (voice ? 0.50f : 1.50f, fs);   // subir ganancia: lento
    levDownCoef  = coefFor (voice ? 0.15f : 0.50f, fs);   // bajar ganancia: mas rapido
    // Compresor
    compAtt      = coefFor (voice ? 0.008f : 0.030f, fs);
    compRel      = coefFor (voice ? 0.120f : 0.250f, fs);
    // Limitador
    limRelCoef   = coefFor (voice ? 0.080f : 0.150f, fs);
}

void LevelMasterAudioProcessor::updateFilters (bool voice, float c)
{
    using Coeffs = juce::dsp::IIR::Coefficients<float>;
    const float fsf = (float) fs;

    for (int ch = 0; ch < 2; ++ch)
    {
        hp[ch].coefficients       = Coeffs::makeHighPass (fsf, 80.f);
        mud[ch].coefficients      = Coeffs::makePeakFilter (fsf, 300.f, 0.8f, dbToLin (-2.5f * c));
        presence[ch].coefficients = Coeffs::makePeakFilter (fsf, voice ? 3500.f : 4000.f, 0.7f,
                                                            dbToLin (4.0f * c));
        air[ch].coefficients      = Coeffs::makeHighShelf (fsf, voice ? 9000.f : 11000.f, 0.7f,
                                                           dbToLin (3.0f * c));
    }
}

void LevelMasterAudioProcessor::prepareToPlay (double sampleRate, int)
{
    fs = sampleRate;

    lookahead = juce::jmax (2, (int) std::round (0.005 * fs));   // 5 ms
    gRing.assign ((size_t) lookahead, 1.f);
    mRing.assign ((size_t) lookahead, 1.f);
    for (auto& d : dRing) d.assign ((size_t) lookahead, 0.f);
    mSum = (double) lookahead;
    wIdx = 0;
    limState = 1.f;
    setLatencySamples (lookahead - 1);

    levEnv = 0.f; levGainDb = 0.f; compEnv = 0.f;

    for (int ch = 0; ch < 2; ++ch)
    {
        hp[ch].reset(); mud[ch].reset(); presence[ch].reset(); air[ch].reset();
    }

    inGainSm.reset (sampleRate, 0.05);
    outGainSm.reset (sampleRate, 0.05);
    inGainSm.setCurrentAndTargetValue (dbToLin (*apvts.getRawParameterValue ("inGain")));
    outGainSm.setCurrentAndTargetValue (dbToLin (*apvts.getRawParameterValue ("outGain")));

    lastMode = -1;      // fuerza recalculo en el primer bloque
    lastClarity = -1.f;
}

//==============================================================================
void LevelMasterAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    if (apvts.getRawParameterValue ("bypass")->load() > 0.5f)
        return;

    const int numSamples = buffer.getNumSamples();
    const int nCh = juce::jmin (buffer.getNumChannels(), 2);
    if (nCh == 0) return;

    // --- Parametros ---
    const int   mode      = (int) apvts.getRawParameterValue ("mode")->load();
    const bool  voice     = (mode == 0);
    const float targetDb  = apvts.getRawParameterValue ("target")->load();
    const float levAmt    = apvts.getRawParameterValue ("levelAmt")->load() * 0.01f;
    const float thresh    = apvts.getRawParameterValue ("compThresh")->load();
    const float ratio     = apvts.getRawParameterValue ("compRatio")->load();
    const float clarity   = apvts.getRawParameterValue ("clarity")->load() * 0.01f;
    const float ceilLin   = dbToLin (apvts.getRawParameterValue ("ceiling")->load());

    inGainSm.setTargetValue (dbToLin (apvts.getRawParameterValue ("inGain")->load()));
    outGainSm.setTargetValue (dbToLin (apvts.getRawParameterValue ("outGain")->load()));

    if (mode != lastMode)
    {
        applyMode (voice);
        updateFilters (voice, clarity);
        lastMode = mode;
        lastClarity = clarity;
    }
    else if (std::abs (clarity - lastClarity) > 1.0e-4f)
    {
        updateFilters (voice, clarity);
        lastClarity = clarity;
    }

    constexpr float levRangeDb = 12.f;     // maximo +/- que mueve el nivelador
    constexpr float gateDb     = -50.f;    // por debajo no se sube ganancia (evita subir ruido)
    constexpr float kneeDb     = 6.f;
    const float slope = 1.f - 1.f / ratio;

    float* data[2] = { buffer.getWritePointer (0), nCh > 1 ? buffer.getWritePointer (1) : nullptr };

    for (int i = 0; i < numSamples; ++i)
    {
        float x[2] = { 0.f, 0.f };
        const float gIn = inGainSm.getNextValue();
        const float gOut = outGainSm.getNextValue();

        for (int c = 0; c < nCh; ++c)
        {
            x[c] = data[c][i] * gIn;
            if (voice) x[c] = hp[c].processSample (x[c]);   // quita graves/golpes de respiracion
        }

        // ---------- 1) NIVELADOR (gain-rider lento hacia el nivel objetivo) ----------
        float pw = 0.f;
        for (int c = 0; c < nCh; ++c) pw += x[c] * x[c];
        pw /= (float) nCh;
        levEnv = detCoef * levEnv + (1.f - detCoef) * pw;

        const float rmsDb = 10.f * std::log10 (levEnv + 1.0e-12f);
        float desired = levGainDb;                                  // en silencio: mantener
        if (rmsDb > gateDb)
            desired = juce::jlimit (-levRangeDb, levRangeDb, targetDb - rmsDb) * levAmt;

        const float lc = (desired > levGainDb) ? levUpCoef : levDownCoef;
        levGainDb = lc * levGainDb + (1.f - lc) * desired;
        const float levLin = dbToLin (levGainDb);
        for (int c = 0; c < nCh; ++c) x[c] *= levLin;

        // ---------- 2) COMPRESOR (soft-knee, stereo linkeado) ----------
        float pk = 0.f;
        for (int c = 0; c < nCh; ++c) pk = juce::jmax (pk, std::abs (x[c]));
        const float over = linToDb (pk + 1.0e-9f) - thresh;

        float grDb = 0.f;
        if (over >= kneeDb * 0.5f)       grDb = over * slope;
        else if (over > -kneeDb * 0.5f)  grDb = slope * (over + kneeDb * 0.5f) * (over + kneeDb * 0.5f) / (2.f * kneeDb);

        const float cc = (grDb > compEnv) ? compAtt : compRel;
        compEnv = cc * compEnv + (1.f - cc) * grDb;
        const float compLin = dbToLin (-compEnv);
        for (int c = 0; c < nCh; ++c) x[c] *= compLin;

        // ---------- 3) NITIDEZ (menos "barro", mas presencia y aire) ----------
        if (clarity > 0.001f)
        {
            for (int c = 0; c < nCh; ++c)
            {
                float y = mud[c].processSample (x[c]);
                y = presence[c].processSample (y);
                y = air[c].processSample (y);
                x[c] = y;
            }
        }

        // ---------- 4) VOLUMEN (empuja la senal hacia el limitador) ----------
        for (int c = 0; c < nCh; ++c) x[c] *= gOut;

        // ---------- 5) LIMITADOR con lookahead (sin overshoot de muestra) ----------
        float lp = 0.f;
        for (int c = 0; c < nCh; ++c) lp = juce::jmax (lp, std::abs (x[c]));
        const float tg = (lp > ceilLin) ? ceilLin / lp : 1.f;
        limState = (tg < limState) ? tg : limRelCoef * limState + (1.f - limRelCoef) * tg;

        gRing[(size_t) wIdx] = limState;
        float m = 1.f;
        for (int k = 0; k < lookahead; ++k) m = juce::jmin (m, gRing[(size_t) k]);

        mSum += (double) m - (double) mRing[(size_t) wIdx];
        mRing[(size_t) wIdx] = m;
        const float s = (float) (mSum / (double) lookahead);

        const int rIdx = (wIdx + 1) % lookahead;     // muestra de hace (lookahead-1)
        for (int c = 0; c < nCh; ++c)
        {
            dRing[c][(size_t) wIdx] = x[c];
            const float out = dRing[c][(size_t) rIdx] * s;
            data[c][i] = juce::jlimit (-ceilLin, ceilLin, out);   // seguro final
        }
        wIdx = rIdx;
    }
}

//==============================================================================
void LevelMasterAudioProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    if (auto xml = apvts.copyState().createXml())
        copyXmlToBinary (*xml, dest);
}

void LevelMasterAudioProcessor::setStateInformation (const void* data, int size)
{
    if (auto xml = getXmlFromBinary (data, size))
        if (xml->hasTagName (apvts.state.getType()))
            apvts.replaceState (juce::ValueTree::fromXml (*xml));
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new LevelMasterAudioProcessor();
}
