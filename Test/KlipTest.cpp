#include "../Source/PluginProcessor.h"
#include "../Source/PluginEditor.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <cstdio>

using Proc = std::unique_ptr<KlipProcessor>;

static void setParam (KlipProcessor& p, const char* id, float real)
{
    auto* prm = p.apvts.getParameter (id);
    prm->setValueNotifyingHost (prm->convertTo0to1 (real));
}

static Proc make (double sr = 48000.0, int bs = 512)
{
    auto p = std::make_unique<KlipProcessor>();
    p->prepareToPlay (sr, bs);
    return p;
}

// runs `total` samples of gen(t) through the plugin, returns the output of channel 0
static std::vector<float> run (KlipProcessor& p, int total, const std::function<float (long)>& gen, int bs = 512)
{
    std::vector<float> out;
    juce::AudioBuffer<float> buf (2, bs);
    juce::MidiBuffer midi;
    long t = 0;
    for (int done = 0; done < total; done += bs)
    {
        for (int i = 0; i < bs; ++i, ++t) { buf.setSample (0, i, gen (t)); buf.setSample (1, i, gen (t)); }
        p.processBlock (buf, midi);
        for (int i = 0; i < bs; ++i) out.push_back (buf.getSample (0, i));
    }
    return out;
}

static float peakOf (const std::vector<float>& v, size_t from = 2000)
{
    float pk = 0.0f;
    for (size_t i = from; i < v.size(); ++i) pk = juce::jmax (pk, std::abs (v[i]));
    return pk;
}

// the latency changes inside processBlock, so let one silent block pass before asking for it
static int latencyAfterWarmup (KlipProcessor& p)
{
    juce::AudioBuffer<float> b (2, 512); b.clear();
    juce::MidiBuffer m;
    p.processBlock (b, m);
    return p.getLatencySamples();
}

static int fails = 0;
static void check (bool ok, const juce::String& what) { std::printf ("%s  %s\n", ok ? "ok  " : "FAIL", what.toRawUTF8()); if (! ok) ++fails; }

static float sine (long t, float amp, double hz = 110.0) { return amp * (float) std::sin (2.0 * juce::MathConstants<double>::pi * hz * (double) t / 48000.0); }

static int snapshot (const juce::File& file, int width, int view = 2)
{
    auto p = make();
    setParam (*p, "gainIn", 9.0f); setParam (*p, "ceiling", -6.0f); setParam (*p, "type", 1); setParam (*p, "view", (float) view);
    long t0 = 0;
    auto gen = [&t0] (long t) { return sine (t + t0, 0.55f, 55.0) + sine (t + t0, 0.2f, 110.0); };
    run (*p, 48000 * 10, gen); t0 += 48000 * 10;
    if (auto* h = std::getenv ("HEAD")) setParam (*p, "headroom", (float) std::atoi (h));
    std::unique_ptr<juce::AudioProcessorEditor> ed (p->createEditor());
    ed->setVisible (true);
    if (width > 0) ed->setSize (width, juce::roundToInt ((float) width * 462.0f / 860.0f));
    for (int i = 0; i < 4; ++i) { run (*p, 2048, gen); t0 += 2048; static_cast<KlipEditor*> (ed.get())->refreshForTest(); }
    auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 2.0f);
    juce::FileOutputStream os (file);
    os.setPosition (0); os.truncate();
    const bool ok = os.openedOk() && juce::PNGImageFormat().writeImageToStream (img, os);
    std::printf ("snapshot %s: %s (%d x %d)\n", file.getFullPathName().toRawUTF8(), ok ? "written" : "FAILED", img.getWidth(), img.getHeight());
    ed.reset();
    return ok ? 0 : 1;
}

// LOOP=file.wav BPM=174 GAIN=9 CEIL=-6 TYPE=0..5 OS=0..3 MIX=100 VIEW=0..8 STOP=seconds: the picture of a real loop played in time with a host
static int snapshotLoop (const juce::File& file, int width)
{
    juce::AudioFormatManager fm; fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> rd (fm.createReaderFor (juce::File (std::getenv ("LOOP"))));
    if (rd == nullptr) { std::printf ("cannot read the loop\n"); return 1; }
    juce::AudioBuffer<float> loop (2, (int) rd->lengthInSamples);
    rd->read (&loop, 0, (int) rd->lengthInSamples, 0, true, true);
    if (rd->numChannels < 2) loop.copyFrom (1, 0, loop, 0, 0, loop.getNumSamples());
    const double sr = rd->sampleRate;
    struct Head : juce::AudioPlayHead
    {
        double bpm = 120.0, ppq = 0.0;
        juce::Optional<PositionInfo> getPosition() const override
        {
            PositionInfo i; i.setBpm (bpm); i.setPpqPosition (ppq); i.setIsPlaying (true);
            i.setTimeSignature (juce::AudioPlayHead::TimeSignature { 4, 4 });
            return i;
        }
    } head;
    if (auto* b = std::getenv ("BPM")) head.bpm = std::atof (b);
    auto p = make (sr);
    auto env = [] (const char* name, float def) { auto* v = std::getenv (name); return v != nullptr ? (float) std::atof (v) : def; };
    setParam (*p, "gainIn", env ("GAIN", 9.0f)); setParam (*p, "ceiling", env ("CEIL", -6.0f)); setParam (*p, "type", env ("TYPE", 1.0f));
    setParam (*p, "os", env ("OS", 0.0f)); setParam (*p, "mix", env ("MIX", 100.0f)); setParam (*p, "view", env ("VIEW", 6.0f));
    if (auto* h = std::getenv ("HEAD")) setParam (*p, "headroom", (float) std::atoi (h));
    p->setPlayHead (&head);
    std::unique_ptr<juce::AudioProcessorEditor> ed (p->createEditor());
    ed->setVisible (true);
    if (width > 0) ed->setSize (width, juce::roundToInt ((float) width * 462.0f / 860.0f));
    const int total = juce::jmin (loop.getNumSamples(), (int) (env ("STOP", 1.0e6f) * (float) sr)) / 512 * 512;
    juce::AudioBuffer<float> buf (2, 512);
    juce::MidiBuffer midi;
    for (int pos = 0; pos < total; pos += 512)
    {
        for (int ch = 0; ch < 2; ++ch) buf.copyFrom (ch, 0, loop, ch, pos, 512);
        head.ppq = (double) pos / sr * head.bpm / 60.0;
        p->processBlock (buf, midi);
        if (pos > total - 512 * 40) static_cast<KlipEditor*> (ed.get())->refreshForTest();
    }
    static_cast<KlipEditor*> (ed.get())->refreshForTest();
    auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 2.0f);
    juce::FileOutputStream os (file);
    os.setPosition (0); os.truncate();
    const bool ok = os.openedOk() && juce::PNGImageFormat().writeImageToStream (img, os);
    std::printf ("snapshot %s: %s (%d x %d)\n", file.getFullPathName().toRawUTF8(), ok ? "written" : "FAILED", img.getWidth(), img.getHeight());
    ed.reset();
    return ok ? 0 : 1;
}

// FRAMES=dir (with LOOP, BPM, FPS and the same settings as snapshotLoop): one picture per video frame.
// SCRIPT="2.5:type=2;5:gainIn=8;1-4:ceiling=-2>-12" changes parameters at a time or ramps them between two times.
// RESIZE=seconds pulls the window smaller and back (100 % to 30 %) on a dark canvas with a pointer on the corner.
static int framesLoop (const char* dirName)
{
    juce::AudioFormatManager fm; fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> rd (fm.createReaderFor (juce::File (std::getenv ("LOOP"))));
    if (rd == nullptr) { std::printf ("cannot read the loop\n"); return 1; }
    juce::AudioBuffer<float> loop (2, (int) rd->lengthInSamples);
    rd->read (&loop, 0, (int) rd->lengthInSamples, 0, true, true);
    if (rd->numChannels < 2) loop.copyFrom (1, 0, loop, 0, 0, loop.getNumSamples());
    const double sr = rd->sampleRate;
    struct Head : juce::AudioPlayHead
    {
        double bpm = 120.0, ppq = 0.0;
        juce::Optional<PositionInfo> getPosition() const override
        {
            PositionInfo i; i.setBpm (bpm); i.setPpqPosition (ppq); i.setIsPlaying (true);
            i.setTimeSignature (juce::AudioPlayHead::TimeSignature { 4, 4 });
            return i;
        }
    } head;
    if (auto* b = std::getenv ("BPM")) head.bpm = std::atof (b);
    auto p = make (sr);
    auto env = [] (const char* name, float def) { auto* v = std::getenv (name); return v != nullptr ? (float) std::atof (v) : def; };
    setParam (*p, "gainIn", env ("GAIN", 9.0f)); setParam (*p, "ceiling", env ("CEIL", -6.0f)); setParam (*p, "type", env ("TYPE", 1.0f));
    setParam (*p, "os", env ("OS", 0.0f)); setParam (*p, "mix", env ("MIX", 100.0f)); setParam (*p, "view", env ("VIEW", 6.0f));
    p->setPlayHead (&head);
    std::unique_ptr<juce::AudioProcessorEditor> ed (p->createEditor());
    ed->setVisible (true);

    struct Step { double t0, t1; juce::String id; float v0, v1; };
    std::vector<Step> script;
    if (auto* sc = std::getenv ("SCRIPT"))
    {
        juce::StringArray items; items.addTokens (sc, ";", "");
        for (auto& it : items)
        {
            const auto when = it.upToFirstOccurrenceOf (":", false, false);
            const auto rest = it.fromFirstOccurrenceOf (":", false, false);
            const auto id = rest.upToFirstOccurrenceOf ("=", false, false);
            const auto val = rest.fromFirstOccurrenceOf ("=", false, false);
            Step st { when.upToFirstOccurrenceOf ("-", false, false).getDoubleValue(), -1.0, id, val.upToFirstOccurrenceOf (">", false, false).getFloatValue(), 0.0f };
            if (when.contains ("-")) st.t1 = when.fromFirstOccurrenceOf ("-", false, false).getDoubleValue();
            st.v1 = val.contains (">") ? val.fromFirstOccurrenceOf (">", false, false).getFloatValue() : st.v0;
            script.push_back (st);
        }
    }
    const int fps = std::getenv ("FPS") ? std::atoi (std::getenv ("FPS")) : 30;
    const char* rz = std::getenv ("RESIZE");
    const long total = loop.getNumSamples() / 512 * 512;
    const long nFrames = (long) ((double) total / sr * fps);
    juce::File dir (dirName); dir.createDirectory();
    juce::AudioBuffer<float> buf (2, 512);
    juce::MidiBuffer midi;
    long pos = 0;
    for (long k = 0; k < nFrames; ++k)
    {
        const double tt = (double) k / fps;
        const long target = (long) (tt * sr);
        for (; pos <= target && pos < total; pos += 512)
        {
            for (int ch = 0; ch < 2; ++ch) buf.copyFrom (ch, 0, loop, ch, (int) pos, 512);
            head.ppq = (double) pos / sr * head.bpm / 60.0;
            p->processBlock (buf, midi);
        }
        for (auto& st : script)
        {
            if (st.t1 < 0.0) { if (tt >= st.t0 && tt - st.t0 < 1.0 / fps) setParam (*p, st.id.toRawUTF8(), st.v0); }
            else if (tt >= st.t0 && tt <= st.t1) setParam (*p, st.id.toRawUTF8(), st.v0 + (st.v1 - st.v0) * (float) ((tt - st.t0) / (st.t1 - st.t0)));
        }
        if (rz != nullptr)
        {
            const double sc = 0.65 + 0.35 * std::cos (2.0 * juce::MathConstants<double>::pi * tt / std::atof (rz));
            ed->setSize (juce::roundToInt (860.0 * sc), juce::roundToInt (462.0 * sc));
        }
        static_cast<KlipEditor*> (ed.get())->refreshForTest();
        auto frame = ed->createComponentSnapshot (ed->getLocalBounds(), true, 2.0f);
        if (rz != nullptr)
        {
            const int mx = 40, my = 38;
            juce::Image canvas (juce::Image::ARGB, 1800, 1000, true);
            juce::Graphics cg (canvas);
            cg.fillAll (juce::Colour (0xff111111));
            cg.drawImageAt (frame, mx, my);
            const float cx = (float) (mx + frame.getWidth()) - 10.0f, cy = (float) (my + frame.getHeight()) - 10.0f;
            juce::Path arrow;
            arrow.startNewSubPath (cx, cy);
            arrow.lineTo (cx, cy + 36.0f); arrow.lineTo (cx + 9.0f, cy + 28.0f); arrow.lineTo (cx + 16.0f, cy + 43.0f);
            arrow.lineTo (cx + 22.0f, cy + 40.0f); arrow.lineTo (cx + 15.0f, cy + 26.0f); arrow.lineTo (cx + 27.0f, cy + 26.0f);
            arrow.closeSubPath();
            cg.setColour (juce::Colours::white); cg.fillPath (arrow);
            cg.setColour (juce::Colours::black); cg.strokePath (arrow, juce::PathStrokeType (2.0f));
            frame = canvas;
        }
        juce::FileOutputStream fo (dir.getChildFile (juce::String::formatted ("f%05ld.png", k)));
        fo.setPosition (0); fo.truncate();
        juce::PNGImageFormat().writeImageToStream (frame, fo);
    }
    std::printf ("frames: %ld written to %s\n", nFrames, dirName);
    ed.reset();
    return 0;
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    if (argc > 2 && juce::String (argv[1]) == "--snapshot" && std::getenv ("LOOP") != nullptr && std::getenv ("FRAMES") != nullptr)
        return framesLoop (std::getenv ("FRAMES"));
    if (argc > 2 && juce::String (argv[1]) == "--snapshot" && std::getenv ("LOOP") != nullptr)
        return snapshotLoop (juce::File (argv[2]), argc > 3 ? juce::String (argv[3]).getIntValue() : 0);
    if (argc > 2 && juce::String (argv[1]) == "--snapshot")
        return snapshot (juce::File (argv[2]), argc > 3 ? juce::String (argv[3]).getIntValue() : 0, argc > 4 ? juce::String (argv[4]).getIntValue() : 2);

    const char* names[6] = { "Hard", "Tanh", "Atan", "Cubic", "Sine", "Fold" };

    // 1. every curve keeps the output under the ceiling (oversampling off), and nothing above ceiling gets through
    for (int type = 0; type < 6; ++type)
    {
        auto p = make();
        setParam (*p, "os", 0); setParam (*p, "type", (float) type);
        setParam (*p, "gainIn", 12.0f); setParam (*p, "ceiling", -6.0f);
        const auto out = run (*p, 48000, [] (long t) { return sine (t, 0.9f); });
        const float pk = peakOf (out), lim = std::pow (10.0f, -6.0f / 20.0f);
        check (pk <= lim * 1.001f && pk > lim * 0.6f, juce::String (names[type]) + ": peak stays at or under the ceiling (" + juce::String (pk, 3) + " vs " + juce::String (lim, 3) + ")");
    }

    // 2. below the ceiling every curve is transparent
    for (int type = 0; type < 6; ++type)
    {
        auto p = make();
        setParam (*p, "os", 0); setParam (*p, "type", (float) type); setParam (*p, "ceiling", 0.0f);
        const auto out = run (*p, 24000, [] (long t) { return sine (t, 0.03f); });
        check (std::abs (peakOf (out) - 0.03f) < 0.0006f, juce::String (names[type]) + ": quiet signal is untouched");
    }

    // 3. oversampled output stays close to the ceiling; latency is reported and the dry path is aligned
    for (int os = 1; os <= 3; ++os)
    {
        auto p = make();
        setParam (*p, "os", (float) os); setParam (*p, "type", 0);
        setParam (*p, "gainIn", 12.0f); setParam (*p, "ceiling", -6.0f);
        const auto out = run (*p, 48000, [] (long t) { return sine (t, 0.9f); });
        const float pk = peakOf (out, 6000), lim = std::pow (10.0f, -6.0f / 20.0f);
        check (pk < lim * 1.3f && pk > lim * 0.9f, juce::String ("oversampling ") + juce::String (1 << os) + "x: peak near the ceiling (" + juce::String (pk, 3) + ")");

        auto q = make();
        setParam (*q, "os", (float) os); setParam (*q, "mix", 0.0f); setParam (*q, "gainIn", 0.0f);
        const int lat = latencyAfterWarmup (*q);
        const auto dry = run (*q, 24000, [] (long t) { return sine (t, 0.3f); });
        float err = 0.0f;
        for (size_t i = 4000; i < dry.size(); ++i) err = juce::jmax (err, std::abs (dry[i] - sine ((long) i - lat, 0.3f)));
        check (lat > 0 && err < 0.002f, juce::String ("oversampling ") + juce::String (1 << os) + "x: latency " + juce::String (lat) + ", mix 0 equals delayed input");
    }

    // 4. link: output follows the input in the other direction (quiet signal comes out unchanged)
    {
        auto p = make();
        setParam (*p, "os", 0); setParam (*p, "type", 3); setParam (*p, "ceiling", 0.0f);
        setParam (*p, "gainIn", 6.0f); setParam (*p, "link", 1.0f);
        const auto out = run (*p, 24000, [] (long t) { return sine (t, 0.1f); });
        check (std::abs (peakOf (out, 6000) - 0.1f) < 0.003f, "link: +6 dB in and -6 dB out cancel");
    }

    // 5. bypass is the (delayed) input
    {
        auto p = make();
        setParam (*p, "os", 2); setParam (*p, "gainIn", 12.0f); setParam (*p, "ceiling", -12.0f); setParam (*p, "bypass", 1.0f);
        const int lat = latencyAfterWarmup (*p);
        const auto out = run (*p, 24000, [] (long t) { return sine (t, 0.7f); });
        float err = 0.0f;
        for (size_t i = 4000; i < out.size(); ++i) err = juce::jmax (err, std::abs (out[i] - sine ((long) i - lat, 0.7f)));
        check (err < 0.002f, "bypass passes the input untouched (aligned)");
    }

    // 6. no clicks when the settings move (a sweep of input gain and ceiling must not jump)
    {
        auto p = make();
        setParam (*p, "os", 1);
        float worst = 0.0f, prev = 0.0f;
        juce::AudioBuffer<float> buf (2, 128);
        juce::MidiBuffer midi;
        long t = 0;
        for (int b = 0; b < 400; ++b)
        {
            setParam (*p, "gainIn", -12.0f + 24.0f * (float) (b % 100) / 100.0f);
            setParam (*p, "ceiling", -18.0f + 12.0f * (float) (b % 50) / 50.0f);
            for (int i = 0; i < 128; ++i, ++t) { const float v = sine (t, 0.5f, 100.0); buf.setSample (0, i, v); buf.setSample (1, i, v); }
            p->processBlock (buf, midi);
            for (int i = 0; i < 128; ++i)
            {
                const float v = buf.getSample (0, i);
                if (b > 20) worst = juce::jmax (worst, std::abs (v - prev));
                prev = v;
            }
        }
        check (worst < 0.15f, "no jumps while gain and ceiling move (largest step " + juce::String (worst, 3) + ")");
    }

    // 7. different block sizes and a block larger than prepared give the same sound
    {
        auto a = make (48000.0, 512), b = make (48000.0, 256);
        setParam (*a, "os", 2); setParam (*b, "os", 2);
        const auto o1 = run (*a, 24000, [] (long t) { return sine (t, 0.8f); }, 512);
        const auto o2 = run (*b, 24000, [] (long t) { return sine (t, 0.8f); }, 1024);   // 1024 > prepared 256
        float d = 0.0f; for (size_t i = 3000; i < o1.size(); ++i) d = juce::jmax (d, std::abs (o1[i] - o2[i]));
        check (d < 0.01f, "block sizes do not change the sound");
    }

    // 8. the editor builds and draws for every curve and oversampling
    {
        auto p = make();
        run (*p, 24000, [] (long t) { return sine (t, 0.8f); });
        std::unique_ptr<juce::AudioProcessorEditor> ed (p->createEditor());
        ed->setVisible (true);
        bool ok = true;
        for (int type = 0; type < 6; ++type)
            for (int os = 0; os < 4; ++os)
            {
                setParam (*p, "type", (float) type); setParam (*p, "os", (float) os);
                static_cast<KlipEditor*> (ed.get())->refreshForTest();
                ok = ok && ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f).isValid();
            }
        check (ok, "editor renders for every curve and oversampling");
    }

    // 9. bar-synced view: a step in the middle of the bar lands in the middle of the picture
    {
        auto p = make();
        setParam (*p, "os", 0); setParam (*p, "type", 0); setParam (*p, "ceiling", 0.0f); setParam (*p, "view", 6);   // 1 bar = 2 s at 120 bpm
        run (*p, 96000, [] (long t) { return t < 48000 ? 0.0f : 0.5f; });
        float left = 0.0f, right = 1.0f, preRight = 1.0f;
        for (int i = 30; i < 930; ++i) left = juce::jmax (left, std::abs (p->data.colMax[1][i].load()), std::abs (p->data.colMin[1][i].load()));
        for (int i = 990; i < 1890; ++i) { right = juce::jmin (right, p->data.colMin[1][i].load()); preRight = juce::jmin (preRight, p->data.colMin[0][i].load()); }
        check (left < 0.001f && std::abs (right - 0.5f) < 0.001f && std::abs (preRight - 0.5f) < 0.001f, "bar view: the step shows up at half of the bar, before and after");
        std::unique_ptr<juce::AudioProcessorEditor> ed (p->createEditor());
        ed->setVisible (true);
        bool ok = true;
        for (int v = 0; v < 9; ++v) { setParam (*p, "view", (float) v); static_cast<KlipEditor*> (ed.get())->refreshForTest(); ok = ok && ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f).isValid(); }
        check (ok, "editor renders for every view window (ms and bars)");
    }

    // Init: every parameter back to its default, also when Link was on; the version is built in
    {
        auto pHeap = std::make_unique<KlipProcessor>(); auto& p = *pHeap; p.prepareToPlay (48000.0, 512);
        setParam (p, "gainIn", 9.0f); setParam (p, "ceiling", -6.0f); setParam (p, "type", 3); setParam (p, "os", 2); setParam (p, "mix", 40.0f);
        setParam (p, "link", 1.0f); setParam (p, "bypass", 1.0f); setParam (p, "view", 7);
        p.resetAllToDefaults();
        bool ok = true;
        for (auto* prm : p.getParameters())
            if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (prm))
                ok = ok && std::abs (rp->getValue() - rp->getDefaultValue()) < 1.0e-4f;
        check (ok, "Init resets every parameter to its default");
        check (juce::String (KLIP_VERSION).isNotEmpty(), "the version string is built in");
        std::unique_ptr<juce::AudioProcessorEditor> ed (p.createEditor());
        ed->setVisible (true);
        check (ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f).isValid(), "editor with the Init button and the version draws");
    }

    // double-click on the number under a knob: type an exact value
    {
        auto pHeap = std::make_unique<KlipProcessor>(); auto& p = *pHeap; p.prepareToPlay (48000.0, 512);
        std::unique_ptr<juce::AudioProcessorEditor> ed (p.createEditor());
        ed->setVisible (true);
        auto typeInto = [&] (int x, const char* text, bool escape)
        {
            for (auto* c : ed->getChildren())
                if (c->getX() == x && c->getWidth() == 90 && c->getHeight() == 16)
                {
                    const auto now = juce::Time::getCurrentTime();
                    const juce::Point<float> pos (10.0f, 5.0f);
                    juce::MouseEvent e (juce::Desktop::getInstance().getMainMouseSource(), pos, juce::ModifierKeys(), 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, c, c, now, pos, now, 2, false);
                    c->mouseDoubleClick (e);
                    if (auto* te = dynamic_cast<juce::TextEditor*> (c->getChildComponent (0)))
                    {
                        te->setText (text, false);
                        if (escape) te->onEscapeKey(); else te->onReturnKey();
                        return true;
                    }
                }
            return false;
        };
        const bool a = typeInto (275, "-3,1 dB", false);          // Ceiling
        const float ceil1 = p.apvts.getRawParameterValue ("ceiling")->load();
        const bool b = typeInto (383, "50 %", false);             // Mix
        const float mix1 = p.apvts.getRawParameterValue ("mix")->load();
        const bool c2 = typeInto (275, "-20", true);              // Esc cancels
        const float ceil2 = p.apvts.getRawParameterValue ("ceiling")->load();
        const bool d = typeInto (43, "99", false);                // Input is limited to +24 dB
        const float in1 = p.apvts.getRawParameterValue ("gainIn")->load();
        check (a && b && c2 && d && std::abs (ceil1 + 3.1f) < 0.01f && std::abs (mix1 - 50.0f) < 0.01f && std::abs (ceil2 + 3.1f) < 0.01f && std::abs (in1 - 24.0f) < 0.01f,
               "double-click on a knob value: typed numbers set the parameter (dB and % are accepted), Esc cancels, the range is kept");
    }

    std::printf (fails == 0 ? "ALL OK\n" : "FAILURES: %d\n", fails);
    return fails == 0 ? 0 : 1;
}
