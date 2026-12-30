#include "Processor.h"
namespace
{
const juce::Colour green (0xff66ff14), black (0xff050805), panel (0xff0f180f);

struct Pad : juce::Button
{
    Pad() : juce::Button ({}) {}
    juce::String text;
    std::vector<float> peaks;
    bool lit = false;
    void paintButton (juce::Graphics& g, bool over, bool) override
    {
        auto r = getLocalBounds().toFloat().reduced (2);
        g.setColour (lit ? green.withAlpha (0.25f) : panel); g.fillRoundedRectangle (r, 6);
        g.setColour (green.withAlpha (over || lit ? 1.0f : 0.45f)); g.drawRoundedRectangle (r, 6, 1.5f);
        const float mid = r.getCentreY() + 8, w = (r.getWidth() - 10) / (float) juce::jmax (1, (int) peaks.size());
        g.setColour (green);
        for (size_t i = 0; i < peaks.size(); ++i)
        {
            const float h = juce::jlimit (1.0f, r.getHeight() * 0.6f, peaks[i] * r.getHeight() * 0.6f);
            g.fillRect (r.getX() + 5 + w * (float) i, mid - h / 2, juce::jmax (1.0f, w - 1), h);
        }
        g.setColour (juce::Colours::white); g.setFont (juce::FontOptions (16.0f));
        g.drawText (text, getLocalBounds().removeFromTop (24), juce::Justification::centred);
    }
};

struct DragBox : juce::Component
{
    KoProcessor& proc;
    bool dragging = false;
    DragBox (KoProcessor& p) : proc (p) {}
    void paint (juce::Graphics& g) override
    {
        g.setColour (juce::Colours::orange); g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (2), 6, 2);
        g.drawFittedText ("DRAG TO\nEXPORT", getLocalBounds(), juce::Justification::centred, 2);
    }
    void mouseDrag (const juce::MouseEvent&) override
    {
        if (dragging) return;
        dragging = true;
        auto f = juce::File::getSpecialLocation (juce::File::tempDirectory)
                     .getNonexistentChildFile ("KO_FX_pattern", ".wav");
        if (proc.writeWav (f))
            juce::DragAndDropContainer::performExternalDragDropOfFiles ({ f.getFullPathName() }, false, this);
    }
    void mouseUp (const juce::MouseEvent&) override { dragging = false; }
};

struct Knob
{
    juce::Slider s { juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow };
    juce::Label l;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> a;
};
struct Toggle
{
    juce::ToggleButton b;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> a;
};

struct KoEditor : juce::AudioProcessorEditor, juce::FileDragAndDropTarget, private juce::Timer
{
    KoProcessor& proc;
    juce::TextButton tabChops { "CHOPS" }, tabFx { "FX" }, gen { "GENERATE" }, undo { "UNDO" }, redo { "REDO" },
                     rev { "REVERSE ALL" }, load { "IMPORTAR" }, live { "EN VIVO" }, save { "GUARDAR WAV" };
    juce::ComboBox length;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> lengthA;
    Pad fwd[8], bwd[8], steps[8];
    DragBox drag;
    juce::OwnedArray<Knob> mainKnobs, fxKnobs;
    juce::OwnedArray<Toggle> toggles;
    Toggle bypass;
    std::unique_ptr<juce::FileChooser> chooser;
    int selected = 0, ticks = 0;
    bool fxPage = false;

    Knob* knob (juce::OwnedArray<Knob>& list, const char* id)
    {
        auto* k = list.add (new Knob());
        k->l.setText (proc.apvts.getParameter (id)->getName (30), juce::dontSendNotification);
        k->l.setJustificationType (juce::Justification::centred);
        addAndMakeVisible (k->s); addAndMakeVisible (k->l);
        k->a = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, id, k->s);
        return k;
    }
    void attach (Toggle& t, const char* id, const char* name)
    {
        t.b.setButtonText (name); addAndMakeVisible (t.b);
        t.a = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, id, t.b);
    }

    KoEditor (KoProcessor& p) : AudioProcessorEditor (p), proc (p), drag (p)
    {
        auto& lf = getLookAndFeel();
        lf.setColour (juce::Slider::rotarySliderFillColourId, green);
        lf.setColour (juce::Slider::thumbColourId, juce::Colours::white);
        lf.setColour (juce::TextButton::buttonColourId, panel);
        lf.setColour (juce::ComboBox::backgroundColourId, panel);
        lf.setColour (juce::ToggleButton::tickColourId, green);

        for (auto* b : { &tabChops, &tabFx, &gen, &undo, &redo, &rev, &load, &live, &save }) addAndMakeVisible (b);
        tabChops.onClick = [this] { fxPage = false; resized(); repaint(); };
        tabFx.onClick    = [this] { fxPage = true;  resized(); repaint(); };
        gen.onClick  = [this] { proc.generate(); };
        undo.onClick = [this] { proc.undo(); };
        redo.onClick = [this] { proc.redo(); };
        rev.onClick  = [this] { auto a = proc.getPattern(); for (auto& v : a) v ^= 8; proc.setPattern (a); };
        live.onClick = [this] { proc.goLive(); };
        load.onClick = [this]
        {
            chooser = std::make_unique<juce::FileChooser> ("Importar audio", juce::File(), "*.wav;*.aif;*.aiff;*.flac");
            chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                                  [this] (const juce::FileChooser& c) { proc.importFile (c.getResult()); });
        };
        save.onClick = [this]
        {
            chooser = std::make_unique<juce::FileChooser> ("Guardar WAV", juce::File(), "*.wav");
            chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting,
                                  [this] (const juce::FileChooser& c)
                                  { if (c.getResult() != juce::File()) proc.writeWav (c.getResult().withFileExtension ("wav")); });
        };
        length.addItemList (proc.apvts.getParameter ("length")->getAllValueStrings(), 1);
        addAndMakeVisible (length);
        lengthA = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (proc.apvts, "length", length);

        for (int i = 0; i < 8; ++i)
        {
            for (auto* pad : { &fwd[i], &bwd[i], &steps[i] }) { addAndMakeVisible (pad); pad->text = juce::String (i + 1); }
            steps[i].onClick = [this, i] { selected = i; };
            fwd[i].onClick = [this, i] { assign (i); };
            bwd[i].onClick = [this, i] { assign (i + 8); };
        }
        addAndMakeVisible (drag);
        for (auto* id : { "fade", "pitch", "mix", "output" }) knob (mainKnobs, id);
        for (auto* id : { "drive", "cutoff", "reso", "chRate", "chDepth", "chMix", "thresh", "ratio", "attack",
                          "release", "dTime", "dFb", "dMix", "rSize", "rDamp", "rMix" }) knob (fxKnobs, id);
        const char* ids[]   = { "driveOn", "filterOn", "chorusOn", "compOn", "delayOn", "reverbOn" };
        const char* names[] = { "DRIVE", "FILTER", "CHORUS", "COMPRESSOR", "DELAY", "REVERB" };
        for (int i = 0; i < 6; ++i) attach (*toggles.add (new Toggle()), ids[i], names[i]);
        attach (bypass, "bypass", "BYPASS");

        setSize (960, 640);
        startTimerHz (20);
    }

    void assign (int code)
    {
        auto a = proc.getPattern(); a[(size_t) selected] = code; proc.setPattern (a);
        selected = (selected + 1) % 8;
    }

    void timerCallback() override
    {
        if (fxPage) return;
        const auto pat = proc.getPattern();
        if (++ticks % 8 == 1)
        {
            const auto s = proc.copySource();
            const int slice = s.getNumSamples() / 8;
            for (int k = 0; k < 8; ++k)
            {
                std::vector<float> v;
                for (int i = 0; i < 24 && slice >= 24; ++i)
                    v.push_back (s.getMagnitude (k * slice + i * (slice / 24), slice / 24));
                fwd[k].peaks = v;
                std::reverse (v.begin(), v.end());
                bwd[k].peaks = v;
            }
        }
        for (int i = 0; i < 8; ++i)
        {
            const int code = pat[(size_t) i];
            steps[i].text = juce::String (code % 8 + 1) + (code >= 8 ? " REV" : " FWD");
            steps[i].lit = i == selected;
            steps[i].peaks = (code >= 8 ? bwd : fwd)[code % 8].peaks;
            for (auto* pad : { &fwd[i], &bwd[i], &steps[i] }) pad->repaint();
        }
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (black);
        g.setColour (green); g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (4), 12, 2);
        g.setFont (juce::FontOptions (36.0f, juce::Font::bold));
        g.drawText ("KO FX", 24, 14, 150, 40, juce::Justification::centredLeft);
        if (! fxPage)
        {
            g.setFont (juce::FontOptions (15.0f, juce::Font::bold));
            g.drawText ("FORWARD", 20, 108, 800, 20, juce::Justification::centred);
            g.drawText ("REVERSE", 20, 236, 800, 20, juce::Justification::centred);
            g.drawText ("PATRON (elige un paso y luego un corte)", 20, 364, 800, 20, juce::Justification::centred);
        }
    }

    void resized() override
    {
        tabChops.setBounds (190, 20, 90, 30);  tabFx.setBounds (282, 20, 90, 30);
        gen.setBounds (400, 20, 120, 30);      undo.setBounds (530, 20, 70, 30);
        redo.setBounds (604, 20, 70, 30);      bypass.b.setBounds (840, 20, 100, 30);
        length.setBounds (360, 70, 130, 28);   rev.setBounds (500, 70, 120, 28);
        for (int i = 0; i < 8; ++i)
        {
            const int x = 20 + i * 100;
            fwd[i].setBounds (x, 130, 96, 100); bwd[i].setBounds (x, 258, 96, 100);
            steps[i].setBounds (x, 386, 96, 90);
        }
        drag.setBounds (835, 130, 105, 90);    load.setBounds (835, 240, 105, 30);
        live.setBounds (835, 276, 105, 30);    save.setBounds (835, 312, 105, 30);
        for (int i = 0; i < mainKnobs.size(); ++i)
        {
            const int x = 100 + i * 200;
            mainKnobs[i]->l.setBounds (x, 495, 160, 20); mainKnobs[i]->s.setBounds (x, 515, 160, 110);
        }
        // Pagina FX: 6 modulos en rejilla de 3 x 2 (encima de los controles principales)
        const int count[] = { 1, 2, 3, 4, 3, 3 };
        for (int m = 0, k = 0; m < 6; ++m)
        {
            const int x = 20 + (m % 3) * 310, y = 80 + (m / 3) * 200;
            toggles[m]->b.setBounds (x, y, 200, 28);
            for (int j = 0; j < count[m]; ++j, ++k)
            {
                const int w = 300 / count[m];
                fxKnobs[k]->l.setBounds (x + j * w, y + 35, w, 20);
                fxKnobs[k]->s.setBounds (x + j * w, y + 55, w, 110);
            }
        }
        for (auto* k : fxKnobs) { k->s.setVisible (fxPage); k->l.setVisible (fxPage); }
        for (auto* t : toggles) t->b.setVisible (fxPage);
        for (int i = 0; i < 8; ++i)
            for (auto* pad : { &fwd[i], &bwd[i], &steps[i] }) pad->setVisible (! fxPage);
        for (auto* c : std::initializer_list<juce::Component*> { &length, &rev, &drag, &load, &live, &save })
            c->setVisible (! fxPage);
    }

    bool isInterestedInFileDrag (const juce::StringArray&) override { return true; }
    void filesDropped (const juce::StringArray& f, int, int) override { proc.importFile (juce::File (f[0])); }
};
}

juce::AudioProcessorEditor* KoProcessor::createEditor() { return new KoEditor (*this); }
