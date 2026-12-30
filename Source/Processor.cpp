#include "Processor.h"

juce::AudioProcessorValueTreeState::ParameterLayout KoProcessor::layout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout l;
    auto f = [&] (const char* id, const char* name, float lo, float hi, float def)
    { l.add (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { id, 1 }, name,
             juce::NormalisableRange<float> (lo, hi, 0.01f), def)); };
    auto b = [&] (const char* id, const char* name)
    { l.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { id, 1 }, name, false)); };

    l.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { "length", 1 }, "Length",
           juce::StringArray { "1/4 Bar", "1/2 Bar", "1 Bar", "2 Bars", "4 Bars" }, 2));
    f ("fade", "Fade ms", 0, 50, 5);      f ("pitch", "Pitch st", -12, 12, 0);
    f ("mix", "Mix", 0, 1, 1);            f ("output", "Output dB", -60, 6, 0);
    b ("bypass", "Bypass");
    b ("driveOn", "Drive On");            f ("drive", "Drive dB", 0, 36, 12);
    b ("filterOn", "Filter On");          f ("cutoff", "Cutoff Hz", 30, 18000, 2000);
    f ("reso", "Resonance", 0.3f, 8, 0.7f);
    b ("chorusOn", "Chorus On");          f ("chRate", "Chorus Rate", 0.05f, 8, 1);
    f ("chDepth", "Chorus Depth", 0, 1, 0.3f); f ("chMix", "Chorus Mix", 0, 1, 0.5f);
    b ("compOn", "Comp On");              f ("thresh", "Threshold dB", -48, 0, -18);
    f ("ratio", "Ratio", 1, 20, 4);       f ("attack", "Attack ms", 0.1f, 100, 10);
    f ("release", "Release ms", 10, 1000, 120);
    b ("delayOn", "Delay On");            f ("dTime", "Delay ms", 20, 2000, 375);
    f ("dFb", "Feedback", 0, 0.92f, 0.35f); f ("dMix", "Delay Mix", 0, 1, 0.3f);
    b ("reverbOn", "Reverb On");          f ("rSize", "Size", 0, 1, 0.6f);
    f ("rDamp", "Damp", 0, 1, 0.4f);      f ("rMix", "Reverb Mix", 0, 1, 0.25f);
    return l;
}

KoProcessor::KoProcessor()
    : AudioProcessor (BusesProperties().withInput ("In", juce::AudioChannelSet::stereo(), true)
                                       .withOutput ("Out", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "KOFX", layout())
{
    for (int i = 0; i < 8; ++i) pattern[(size_t) i] = i % 2 ? i + 8 : i;   // Reverse Every Other
}

bool KoProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    return l.getMainInputChannelSet() == juce::AudioChannelSet::stereo()
        && l.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

void KoProcessor::prepareToPlay (double rate, int block)
{
    const juce::SpinLock::ScopedLockType sl (lock);
    const bool keep = imported && juce::approximatelyEqual (rate, sr);
    sr = rate;
    maxLen = (int) (sr * 24.0);          // 4 compases a 40 BPM
    rec.setSize (2, maxLen); rec.clear();
    if (! keep) { src.setSize (2, maxLen); src.clear(); srcLen = 0; imported = false; }
    dry.setSize (2, block);
    phase = lastPos = 0.0;

    juce::dsp::ProcessSpec spec { sr, (juce::uint32) block, 2 };
    delay.setMaximumDelayInSamples ((int) (sr * 2.0) + 4);
    filter.prepare (spec); chorus.prepare (spec); comp.prepare (spec);
    delay.prepare (spec); reverb.prepare (spec);
    mix.reset (sr, 0.02); gain.reset (sr, 0.02); delayTime.reset (sr, 0.1);
    delayTime.setCurrentAndTargetValue (p ("dTime") * 0.001f * (float) sr);
}

void KoProcessor::processBlock (juce::AudioBuffer<float>& buf, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    if (p ("bypass") > 0.5f) return;
    const int n = buf.getNumSamples();
    dry.setSize (2, n, false, false, true);
    for (int c = 0; c < 2; ++c) dry.copyFrom (c, 0, buf, c, 0, n);

    renderChops (buf);
    renderFx (buf);

    mix.setTargetValue (p ("mix"));
    gain.setTargetValue (juce::Decibels::decibelsToGain (p ("output"), -60.0f));
    for (int i = 0; i < n; ++i)
    {
        const float m = mix.getNextValue(), g = gain.getNextValue();
        for (int c = 0; c < 2; ++c)
            buf.setSample (c, i, (dry.getSample (c, i) * (1 - m) + buf.getSample (c, i) * m) * g);
    }
}

void KoProcessor::renderChops (juce::AudioBuffer<float>& buf)
{
    const juce::SpinLock::ScopedTryLockType tl (lock);
    if (! tl.isLocked() || maxLen == 0) return;

    static const double beats[] = { 1, 2, 4, 8, 16 };
    const double cycleBeats = beats[(int) p ("length")];
    double bpm = 120.0;
    juce::Optional<double> ppq;
    if (auto* head = getPlayHead())
        if (auto pos = head->getPosition())
        {
            if (auto t = pos->getBpm()) bpm = *t;
            if (pos->getIsPlaying()) ppq = pos->getPpqPosition();
        }
    const double L = juce::jlimit (64.0, (double) maxLen, cycleBeats * 60.0 / bpm * sr);
    if (ppq) { double x = std::fmod (*ppq, cycleBeats); if (x < 0) x += cycleBeats; phase = x / cycleBeats * L; }

    const double rate = std::pow (2.0, p ("pitch") / 12.0);
    const double fade = juce::jmax (1.0, p ("fade") * 0.001 * sr);

    for (int i = 0; i < buf.getNumSamples(); ++i)
    {
        if (phase >= L) phase = std::fmod (phase, L);
        if (lastPos - phase > L * 0.5 && ! imported)     // ciclo completo grabado
        {
            std::swap (rec, src);
            srcLen = (int) L;
        }
        lastPos = phase;
        const int w = juce::jmin ((int) phase, maxLen - 1);
        for (int c = 0; c < 2; ++c) rec.setSample (c, w, buf.getSample (c, i));

        if (srcLen >= 64)
        {
            const double stepLen = L / 8.0, slice = srcLen / 8.0;
            const int step = juce::jmin (7, (int) (phase / stepLen));
            const double local = phase - step * stepLen;
            const int code = pattern[(size_t) step].load();
            const double off = std::fmod (local * rate, slice);
            const double at = (code % 8) * slice + (code >= 8 ? slice - 1.0 - off : off);
            const double edge = juce::jmin (juce::jmin (local, stepLen - local), juce::jmin (off, slice - off));
            const float env = (float) juce::jlimit (0.0, 1.0, edge / fade);
            const int a = juce::jlimit (0, srcLen - 1, (int) at), b = juce::jmin (a + 1, srcLen - 1);
            const float fr = (float) juce::jlimit (0.0, 1.0, at - a);
            for (int c = 0; c < 2; ++c)
                buf.setSample (c, i, env * (src.getSample (c, a) * (1 - fr) + src.getSample (c, b) * fr));
        }
        phase += 1.0;
    }
}

void KoProcessor::renderFx (juce::AudioBuffer<float>& buf)
{
    juce::dsp::AudioBlock<float> block (buf);
    juce::dsp::ProcessContextReplacing<float> ctx (block);
    const int n = buf.getNumSamples();

    if (p ("driveOn") > 0.5f)
    {
        const float d = juce::Decibels::decibelsToGain (p ("drive")), norm = 1.0f / std::tanh (d);
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < n; ++i)
                buf.setSample (c, i, 0.7f * norm * std::tanh (d * buf.getSample (c, i)));
    }
    if (p ("filterOn") > 0.5f)
    {
        filter.setCutoffFrequency (juce::jmin (p ("cutoff"), (float) sr * 0.45f));
        filter.setResonance (p ("reso"));
        filter.process (ctx);
    }
    if (p ("chorusOn") > 0.5f)
    {
        chorus.setRate (p ("chRate")); chorus.setDepth (p ("chDepth")); chorus.setMix (p ("chMix"));
        chorus.setCentreDelay (7.0f);
        chorus.process (ctx);
    }
    if (p ("compOn") > 0.5f)
    {
        comp.setThreshold (p ("thresh")); comp.setRatio (p ("ratio"));
        comp.setAttack (p ("attack")); comp.setRelease (p ("release"));
        comp.process (ctx);
    }
    if (p ("delayOn") > 0.5f)
    {
        delayTime.setTargetValue (p ("dTime") * 0.001f * (float) sr);
        const float fb = p ("dFb"), m = p ("dMix");
        for (int i = 0; i < n; ++i)
        {
            const float t = delayTime.getNextValue();
            for (int c = 0; c < 2; ++c)
            {
                const float in = buf.getSample (c, i), out = delay.popSample (c, t);
                delay.pushSample (c, in + out * fb);
                buf.setSample (c, i, in + out * m);
            }
        }
    }
    if (p ("reverbOn") > 0.5f)
    {
        juce::Reverb::Parameters r;
        r.roomSize = p ("rSize"); r.damping = p ("rDamp");
        r.wetLevel = p ("rMix"); r.dryLevel = 1.0f - p ("rMix");
        reverb.setParameters (r);
        reverb.process (ctx);
    }
}

KoProcessor::Pattern KoProcessor::getPattern() const
{
    Pattern a {};
    for (size_t i = 0; i < 8; ++i) a[i] = pattern[i].load();
    return a;
}
void KoProcessor::setPattern (const Pattern& a, bool remember)
{
    if (remember) { undoStack.push_back (getPattern()); redoStack.clear(); }
    for (size_t i = 0; i < 8; ++i) pattern[i] = juce::jlimit (0, 15, a[i]);
}
void KoProcessor::undo()
{
    if (undoStack.empty()) return;
    redoStack.push_back (getPattern()); setPattern (undoStack.back(), false); undoStack.pop_back();
}
void KoProcessor::redo()
{
    if (redoStack.empty()) return;
    undoStack.push_back (getPattern()); setPattern (redoStack.back(), false); redoStack.pop_back();
}
void KoProcessor::generate()
{
    Pattern a {};
    for (auto& v : a) v = juce::Random::getSystemRandom().nextInt (16);
    setPattern (a);
}

bool KoProcessor::importFile (const juce::File& file)
{
    juce::AudioFormatManager fm; fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (file));
    if (r == nullptr || maxLen == 0 || r->sampleRate <= 0) return false;
    const double ratio = r->sampleRate / sr;
    const int inLen = (int) juce::jmin ((double) r->lengthInSamples, maxLen * ratio);
    if (inLen < 64) return false;
    juce::AudioBuffer<float> in (2, inLen);
    r->read (&in, 0, inLen, 0, true, true);
    const int outLen = juce::jmin (maxLen, (int) (inLen / ratio));

    const juce::SpinLock::ScopedLockType sl (lock);
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < outLen; ++i)
        {
            const double at = i * ratio;
            const int a = juce::jmin ((int) at, inLen - 1), b = juce::jmin (a + 1, inLen - 1);
            const float fr = (float) (at - a);
            src.setSample (c, i, in.getSample (c, a) * (1 - fr) + in.getSample (c, b) * fr);
        }
    srcLen = outLen; imported = true;
    return true;
}
void KoProcessor::goLive()
{
    const juce::SpinLock::ScopedLockType sl (lock);
    imported = false; srcLen = 0;
}
juce::AudioBuffer<float> KoProcessor::copySource()
{
    juce::AudioBuffer<float> out (2, maxLen);
    const juce::SpinLock::ScopedLockType sl (lock);
    for (int c = 0; c < 2 && srcLen > 0; ++c) out.copyFrom (c, 0, src, c, 0, srcLen);
    out.setSize (2, srcLen, true);
    return out;
}

// Exporta el patron de cortes (con fade; sin pitch ni FX)
bool KoProcessor::writeWav (const juce::File& file)
{
    const auto s = copySource();
    const int slice = s.getNumSamples() / 8;
    if (slice < 8) return false;
    juce::AudioBuffer<float> out (2, slice * 8);
    const auto pat = getPattern();
    const int fade = juce::jlimit (1, slice / 2, (int) (p ("fade") * 0.001 * sr));
    for (int c = 0; c < 2; ++c)
        for (int k = 0; k < 8; ++k)
        {
            out.copyFrom (c, k * slice, s, c, (pat[(size_t) k] % 8) * slice, slice);
            if (pat[(size_t) k] >= 8) out.reverse (c, k * slice, slice);
            out.applyGainRamp (c, k * slice, fade, 0.0f, 1.0f);
            out.applyGainRamp (c, (k + 1) * slice - fade, fade, 1.0f, 0.0f);
        }
    file.deleteFile();
    std::unique_ptr<juce::FileOutputStream> os (file.createOutputStream());
    if (os == nullptr) return false;
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (os.get(), sr, 2, 24, {}, 0));
    if (w == nullptr) return false;
    os.release();   // el writer pasa a ser el dueno del stream
    return w->writeFromAudioSampleBuffer (out, 0, out.getNumSamples());
}

void KoProcessor::getStateInformation (juce::MemoryBlock& data)
{
    auto state = apvts.copyState();
    juce::StringArray s;
    for (int v : getPattern()) s.add (juce::String (v));
    state.setProperty ("pattern", s.joinIntoString (","), nullptr);
    if (auto xml = state.createXml()) copyXmlToBinary (*xml, data);
}
void KoProcessor::setStateInformation (const void* data, int size)
{
    if (auto xml = getXmlFromBinary (data, size))
    {
        auto state = juce::ValueTree::fromXml (*xml);
        auto s = juce::StringArray::fromTokens (state.getProperty ("pattern").toString(), ",", "");
        if (s.size() == 8)
        {
            Pattern a {};
            for (int i = 0; i < 8; ++i) a[(size_t) i] = s[i].getIntValue();
            setPattern (a, false);
        }
        apvts.replaceState (state);
    }
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new KoProcessor(); }
