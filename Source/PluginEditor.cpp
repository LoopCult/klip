#include "PluginEditor.h"
#include <BinaryData.h>

namespace
{
const auto cBg       = juce::Colour (0xff111111);
const auto cHeader   = juce::Colour (0xff1a1a1a);
const auto cTile     = juce::Colour (0xff1a1a1a);
const auto cTileEdge = juce::Colour (0xff2c2c2c);
const auto cAccent   = juce::Colour (0xffffe066);
const auto cText     = juce::Colour (0xfff3f3ef);
const auto cDim      = juce::Colour (0xff8d8d87);
const auto cLineBtn  = juce::Colour (0xff4a4a4a);
const auto cRed      = juce::Colour (0xffe0475a);

constexpr int W = 860, H = 462;
constexpr int headerH = 38;

juce::Typeface::Ptr typeface (bool bold)
{
    static const auto regular = juce::Typeface::createSystemTypefaceFor (BinaryData::InstrumentSansRegular_ttf, (size_t) BinaryData::InstrumentSansRegular_ttfSize);
    static const auto heavy   = juce::Typeface::createSystemTypefaceFor (BinaryData::InstrumentSansBold_ttf, (size_t) BinaryData::InstrumentSansBold_ttfSize);
    return bold ? heavy : regular;
}

juce::Font font (float size, bool bold = false)
{
    return juce::Font (juce::FontOptions (typeface (bold)).withHeight (size));
}

float interpolate (const float* xs, const float* ys, int n, float x)
{
    if (x <= xs[0]) return ys[0];
    for (int i = 1; i < n; ++i)
        if (x <= xs[i])
            return ys[i - 1] + (ys[i] - ys[i - 1]) * (x - xs[i - 1]) / (xs[i] - xs[i - 1]);
    return ys[n - 1];
}

float toDb (float amp) { return 20.0f * std::log10 (juce::jmax (amp, 1.0e-6f)); }

// Amplitude axis (same curve as the Arkitekt scope): 0 at the centre line, 1 at the outer edge. The edge is 0 dBFS
// plus the headroom `hr` (0, 3 ... 12 dB), so peaks above full scale can be shown.
float scopePos (float amp, float hr)
{
    static const float db[]  = { -60.0f, -36.0f, -24.0f, -18.0f, -12.0f, -6.0f, 0.0f, 3.0f, 6.0f, 9.0f, 12.0f };
    static const float pos[] = { 0.0f, 0.07f, 0.12f, 0.167f, 0.34f, 0.594f, 1.0f, 1.2f, 1.4f, 1.6f, 1.8f };
    return juce::jmin (1.0f, interpolate (db, pos, 11, toDb (amp)) / interpolate (db, pos, 11, hr));
}

// full strength for the first 55% of the width, then an eased fade to nothing at the right edge (same as Skop / Arkitekt)
float fadeAt (float t)
{
    if (t <= 0.55f) return 1.0f;
    const float u = juce::jmin (1.0f, (t - 0.55f) / 0.45f);
    return 1.0f - u * u * (3.0f - 2.0f * u);
}

juce::ColourGradient fadeGradient (juce::Colour colour, float x0, float x1)
{
    juce::ColourGradient grad (colour, x0, 0.0f, colour.withAlpha (0.0f), x1, 0.0f, false);
    for (int k = 1; k < 12; ++k)
    {
        const float u = (float) k / 12.0f;
        grad.addColour ((double) (0.55f + 0.45f * u), colour.withMultipliedAlpha (fadeAt (0.55f + 0.45f * u)));
    }
    return grad;
}

float signedPos (float v, float hr) { return v < 0.0f ? -scopePos (-v, hr) : scopePos (v, hr); }

// meter axis: 0 at the top (0 dBFS), 1 at the bottom (-inf)
float meterFrac (float dB)
{
    static const float db[]   = { -80.0f, -50.0f, -40.0f, -30.0f, -20.0f, -15.0f, -10.0f, -6.0f, -3.0f, 0.0f };
    static const float frac[] = { 1.0f, 0.9f, 0.7887f, 0.621f, 0.419f, 0.3194f, 0.2145f, 0.129f, 0.0645f, 0.0f };
    return interpolate (db, frac, 10, dB);
}
}

// ---------------------------------------------------------------------------

class KlipLook : public juce::LookAndFeel_V4
{
public:
    KlipLook() { setDefaultSansSerifTypeface (typeface (false)); }

    void drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos,
                           float startAngle, float endAngle, juce::Slider& s) override
    {
        const auto colour = s.findColour (juce::Slider::rotarySliderFillColourId);
        const auto b = juce::Rectangle<int> (x, y, w, h).toFloat();
        const auto c = b.getCentre();
        const float R = juce::jmin (b.getWidth(), b.getHeight()) * 0.5f - 2.0f;
        const float stroke = juce::jmax (3.0f, R * 0.07f);
        const float arcR = R - stroke * 0.5f;
        const float angle = startAngle + pos * (endAngle - startAngle);
        const float alpha = s.isEnabled() ? 1.0f : 0.45f;

        const float faceR = arcR - stroke * 1.4f;
        g.setColour (juce::Colours::black.withAlpha (0.35f * alpha));
        g.fillEllipse (c.x - faceR, c.y - faceR + 2.0f, faceR * 2.0f, faceR * 2.0f);
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff2e2e30), c.x, c.y - faceR, juce::Colour (0xff19191a), c.x, c.y + faceR, false));
        g.setOpacity (alpha);
        g.fillEllipse (c.x - faceR, c.y - faceR, faceR * 2.0f, faceR * 2.0f);
        g.setColour (juce::Colour (0xff3a3a3c));
        g.drawEllipse (c.x - faceR, c.y - faceR, faceR * 2.0f, faceR * 2.0f, 1.0f);

        juce::Path track, value;
        track.addCentredArc (c.x, c.y, arcR, arcR, 0.0f, startAngle, endAngle, true);
        g.setColour (juce::Colour (0xff3a3a3c));
        g.strokePath (track, juce::PathStrokeType (stroke, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        if (pos > 0.002f)
        {
            value.addCentredArc (c.x, c.y, arcR, arcR, 0.0f, startAngle, angle, true);
            g.setColour (colour.withAlpha (alpha));
            g.strokePath (value, juce::PathStrokeType (stroke, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
        const float dr = arcR - stroke * 1.9f, dotR = juce::jmax (2.5f, R * 0.04f);
        g.setColour (juce::Colours::white.withAlpha (alpha));
        g.fillEllipse (c.x + std::sin (angle) * dr - dotR, c.y - std::cos (angle) * dr - dotR, dotR * 2.0f, dotR * 2.0f);
    }

    void drawCornerResizer (juce::Graphics& g, int w, int h, bool over, bool dragging) override
    {
        g.setColour (cDim.withAlpha (over || dragging ? 1.0f : 0.7f));
        for (int i = 1; i <= 3; ++i)
        {
            const float o = (float) i * 3.0f;
            g.drawLine ((float) w - 1.0f, (float) h - o, (float) w - o, (float) h - 1.0f, 1.0f);
        }
    }

    void drawToggleButton (juce::Graphics& g, juce::ToggleButton& b, bool over, bool) override
    {
        const auto r = b.getLocalBounds().toFloat();
        const bool on = b.getToggleState();
        const auto box = r.reduced (0.5f);
        if (on) { g.setColour (cAccent); g.fillRoundedRectangle (box, 4.0f); }
        else    { g.setColour (over ? cDim : cLineBtn); g.drawRoundedRectangle (box, 4.0f, 1.0f); }
        g.setColour (on ? juce::Colours::black : cText);
        g.setFont (font (13.0f, true));
        g.drawText (b.getButtonText(), r.toNearestInt(), juce::Justification::centred);
    }
};

// ---------------------------------------------------------------------------

// The picture: what comes in (red) and what the clipper lets through (yellow), with the ceiling marked.
class ScopeView : public juce::Component, private juce::Timer
{
public:
    explicit ScopeView (KlipProcessor& p) : proc (p)
    {
        pView = proc.apvts.getRawParameterValue ("view");
        pCeil = proc.apvts.getRawParameterValue ("ceiling");
        pFreeze = proc.apvts.getRawParameterValue ("freeze");
        pHead = proc.apvts.getRawParameterValue ("headroom");
        startTimerHz (30);
    }

    void refresh()
    {
        if (pFreeze->load() > 0.5f) return;                 // frozen: keep the picture as it is
        const int vi = juce::jlimit (0, 8, juce::roundToInt (pView->load()));
        if (vi >= 4)        // bar-synced: the processor fills the columns in step with the host
        {
            for (int i = 0; i < klip::numCols; ++i)
            {
                preMn[i]  = proc.data.colMin[0][i].load (std::memory_order_relaxed);
                preMx[i]  = proc.data.colMax[0][i].load (std::memory_order_relaxed);
                postMn[i] = proc.data.colMin[1][i].load (std::memory_order_relaxed);
                postMx[i] = proc.data.colMax[1][i].load (std::memory_order_relaxed);
            }
        }
        else
            klip::buildColumns (proc.data, KlipProcessor::viewMs[vi], preMn, preMx, postMn, postMx);
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        const auto b = getLocalBounds().toFloat();
        g.setColour (cBg);
        g.fillRoundedRectangle (b, 4.0f);

        const float top = 22.0f, bottom = b.getHeight() - 6.0f;
        const float cy = (top + bottom) * 0.5f, half = (bottom - top) * 0.5f - 2.0f;
        const float left = 38.0f, right = b.getWidth() - 8.0f;
        const int vi = juce::jlimit (0, 8, juce::roundToInt (pView->load()));

        // time axis: fractions of the bar for the bar views, a plain window length for the millisecond views
        g.setFont (font (11.0f));
        if (vi >= 4)
        {
            const double f = KlipProcessor::barFractions[vi - 4];
            const int n = f >= 2.0 ? (int) f : 4;
            const int den = (int) std::lround (4.0 / f);
            for (int k = 1; k <= n; ++k)
            {
                const float x = left + (right - left) * (float) k / (float) n;
                g.setGradientFill (fadeGradient (juce::Colour (0xff1f1f20), left, right));
                g.fillRect (x - 0.5f, top, 1.0f, bottom - top);
                g.setColour (cDim);
                const juce::String label = f >= 2.0 ? juce::String (k) + (k == n ? " bars" : "") : juce::String (k) + "/" + juce::String (den);
                const bool last = k == n;
                g.drawText (label, juce::Rectangle<float> (last ? x - 60.0f : x - 30.0f, 4.0f, 60.0f, 14.0f).toNearestInt(),
                            last ? juce::Justification::centredRight : juce::Justification::centred);
            }
            g.setColour (cDim);
            g.drawText ("0", (int) left, 4, 40, 14, juce::Justification::centredLeft);
        }
        else
        {
            g.setColour (cDim);
            g.drawText (juce::String (KlipProcessor::viewMs[vi], 0) + " ms", (int) right - 60, 4, 58, 14, juce::Justification::centredRight);
        }

        g.setFont (font (11.0f));
        const float hr = 3.0f * (float) headIndex();
        for (int side = -1; side <= 1; side += 2)
            for (float db : { 12.0f, 9.0f, 6.0f, 3.0f, 0.0f, -6.0f, -12.0f, -18.0f })
            {
                if (db > hr) continue;
                const float y = cy + (float) side * half * scopePos (std::pow (10.0f, db / 20.0f), hr);
                g.setGradientFill (fadeGradient (juce::Colour (0xff1f1f20), left, right));
                g.fillRect (left, (float) (int) y, right - left, 1.0f);
                g.setColour (cDim);
                g.drawText (db == 0.0f ? "0" : db > 0.0f ? "+" + juce::String ((int) db) : juce::String ((int) db), 0, (int) y - 7, 34, 14, juce::Justification::centredRight);
            }
        g.setColour (cDim);
        g.drawText (juce::String (juce::CharPointer_UTF8 ("-\xe2\x88\x9e")), 0, (int) cy - 7, 34, 14, juce::Justification::centredRight);

        fillWave (g, preMn, preMx, cRed.withAlpha (0.55f), cy, half, left, right, hr);      // what would have gone through
        fillWave (g, postMn, postMx, cAccent, cy, half, left, right, hr);                  // what does

        // ceiling markers
        const float ceilAmp = std::pow (10.0f, pCeil->load() / 20.0f);
        const float off = half * scopePos (ceilAmp, hr);
        for (int s = -1; s <= 1; s += 2)
            for (float x = left; x < right; x += 8.0f)
            {
                g.setColour (cAccent.withAlpha (0.8f * fadeAt ((x - left) / (right - left))));
                g.fillRect (x, cy + (float) s * off - 0.5f, 4.0f, 1.0f);
            }

        g.setGradientFill (fadeGradient (juce::Colour (0xffd8e2ea).withAlpha (0.9f), left, right));
        g.fillRect (left, (float) (int) cy, right - left, 1.0f);

        drawHeadButtons (g);
    }

    // headroom buttons: "+" at the top, "-" at the bottom, 3 dB per click, up to +12 dB above full scale
    juce::Rectangle<float> plusRect() const  { return { 3.0f, 3.0f, 17.0f, 15.0f }; }
    juce::Rectangle<float> minusRect() const { return { 3.0f, (float) getHeight() - 23.0f, 17.0f, 15.0f }; }
    int headIndex() const { return juce::jlimit (0, 4, juce::roundToInt (pHead->load())); }
    void stepHead (int d)
    {
        const int n = juce::jlimit (0, 4, headIndex() + d);
        if (auto* p = proc.apvts.getParameter ("headroom"))
        {
            p->beginChangeGesture();
            p->setValueNotifyingHost (p->convertTo0to1 ((float) n));
            p->endChangeGesture();
        }
    }
    void mouseDown (const juce::MouseEvent& e) override
    {
        if (plusRect().expanded (3.0f).contains (e.position))       stepHead (1);
        else if (minusRect().expanded (3.0f).contains (e.position)) stepHead (-1);

    }
    void drawHeadButtons (juce::Graphics& g) const
    {
        const int hi = headIndex();
        for (int k = 0; k < 2; ++k)
        {
            const bool plus = k == 0;
            const auto r = plus ? plusRect() : minusRect();
            const bool enabled = plus ? hi < 4 : hi > 0;
            g.setColour (juce::Colour (0xff4a4a4a).withAlpha (enabled ? 1.0f : 0.35f));
            g.drawRoundedRectangle (r.reduced (0.5f), 3.0f, 1.0f);
            g.setColour (cDim.withAlpha (enabled ? 1.0f : 0.4f));
            const auto c = r.getCentre();
            g.fillRect (c.x - 4.0f, c.y - 0.5f, 8.0f, 1.0f);
            if (plus) g.fillRect (c.x - 0.5f, c.y - 4.0f, 1.0f, 8.0f);
        }
    }

private:
    // Skop's drawing: one min/max pair per half pixel (peaks are kept exactly, like a DAW waveform), so flat clipped tops stay flat.
    static void fillWave (juce::Graphics& g, const float* mn, const float* mx, juce::Colour colour, float cy, float half, float left, float right, float hr)
    {
        const int n = juce::jlimit (64, klip::numCols, (int) std::ceil ((right - left) * 2.0f));
        const float dx = (right - left) / (float) n;
        auto yOf = [&] (float v) { return cy - half * signedPos (v, hr); };

        std::vector<float> hi ((size_t) n), lo ((size_t) n);
        for (int i = 0; i < n; ++i)
        {
            const int a = i * klip::numCols / n, b = juce::jmax (a + 1, (i + 1) * klip::numCols / n);
            float mxv = mx[a], mnv = mn[a];
            for (int k = a + 1; k < b; ++k) { mxv = juce::jmax (mxv, mx[k]); mnv = juce::jmin (mnv, mn[k]); }
            hi[(size_t) i] = mxv; lo[(size_t) i] = mnv;
        }
        // join neighbouring pixels so a fast wave fills solid instead of leaving gaps at the zero crossings
        { auto h = hi; auto l = lo;
          for (int i = 1; i < n; ++i) { hi[(size_t) i] = juce::jmax (hi[(size_t) i], h[(size_t) i - 1]); lo[(size_t) i] = juce::jmin (lo[(size_t) i], l[(size_t) i - 1]); } }

        juce::Path path;
        path.startNewSubPath (left, yOf (hi[0]));
        for (int i = 0; i < n; ++i)
        {
            path.lineTo (left + dx * (float) i, yOf (hi[(size_t) i]));
            path.lineTo (left + dx * (float) (i + 1), yOf (hi[(size_t) i]));
        }
        for (int i = n - 1; i >= 0; --i)
        {
            path.lineTo (left + dx * (float) (i + 1), yOf (lo[(size_t) i]));
            path.lineTo (left + dx * (float) i, yOf (lo[(size_t) i]));
        }
        path.closeSubPath();
        g.setGradientFill (fadeGradient (colour, left, right));
        g.fillPath (path);
    }

    void timerCallback() override { refresh(); }

    KlipProcessor& proc;
    std::atomic<float> *pView, *pCeil, *pFreeze, *pHead;
    float preMn[klip::numCols] {}, preMx[klip::numCols] {}, postMn[klip::numCols] {}, postMx[klip::numCols] {};
};

// Peak meters before (IN) and after (OUT) the clipper, with the ceiling marked on both.
class MeterView : public juce::Component, private juce::Timer
{
public:
    explicit MeterView (KlipProcessor& p) : proc (p)
    {
        pCeil = proc.apvts.getRawParameterValue ("ceiling");
        startTimerHz (30);
    }

    static constexpr int barTop = 46, barH = 330, barW = 12;
    juce::Rectangle<float> bar (int i) const
    {
        static const int xs[4] = { 22, 38, 100, 116 };
        return { (float) xs[i], (float) barTop, (float) barW, (float) barH };
    }

    void mouseDown (const juce::MouseEvent&) override { for (auto& m : maxDb) m = -100.0f; repaint(); }

    void paint (juce::Graphics& g) override
    {
        g.setFont (font (13.0f, true));
        g.setColour (cText);
        g.drawText ("IN", 11, 6, 50, 16, juce::Justification::centred);
        g.drawText ("OUT", 89, 6, 50, 16, juce::Justification::centred);
        g.setFont (font (11.0f));
        for (int grp = 0; grp < 2; ++grp)
        {
            const float m = juce::jmax (maxDb[grp * 2], maxDb[grp * 2 + 1]);
            g.setColour (m > 0.0f ? cRed : cDim);
            g.drawText (m > -90.0f ? juce::String (m, 1) : juce::String ("-inf"), 11 + grp * 78, 24, 50, 14, juce::Justification::centred);
        }

        static const int marks[] = { 0, -3, -6, -10, -15, -20, -30, -40, -50 };
        g.setColour (cDim);
        for (int m : marks)
            g.drawText (juce::String (m), 54, barTop + (int) ((float) barH * meterFrac ((float) m)) - 7, 40, 14, juce::Justification::centred);

        const float ceilY = (float) barTop + (float) barH * meterFrac (pCeil->load());
        for (int i = 0; i < 4; ++i)
        {
            const auto r = bar (i);
            g.setColour (juce::Colour (0xff0e0e0f));
            g.fillRect (r);
            const float y = r.getY() + r.getHeight() * meterFrac (level[i]);
            g.setColour (level[i] > pCeil->load() + 0.05f && i < 2 ? cRed : juce::Colour (0xffc8c8ca));
            g.fillRect (r.withTop (y));
            const float hy = r.getY() + r.getHeight() * meterFrac (hold[i]);
            g.setColour (juce::Colour (0xffe8e8ea));
            g.fillRect (r.getX(), hy - 1.0f, r.getWidth(), 2.0f);
            g.setColour (cAccent);
            g.fillRect (r.getX() - 3.0f, ceilY - 0.5f, r.getWidth() + 6.0f, 1.5f);      // ceiling
        }
        g.setColour (cText);
        g.setFont (font (12.0f, true));
        for (int i = 0; i < 4; ++i)
            g.drawText (i % 2 == 0 ? "L" : "R", (int) bar (i).getX() - 4, barTop + barH + 4, barW + 8, 14, juce::Justification::centred);
    }

    void tick()
    {
        constexpr float dt = 1.0f / 30.0f;
        for (int i = 0; i < 4; ++i)
        {
            const float db = toDb (proc.takeMeter (i));
            level[i] = db > level[i] ? db : juce::jmax (db, level[i] - 30.0f * dt);
            if (db >= hold[i]) { hold[i] = db; holdTime[i] = 1.2f; }
            else if ((holdTime[i] -= dt) <= 0.0f) hold[i] = juce::jmax (level[i], hold[i] - 20.0f * dt);
            maxDb[i] = juce::jmax (maxDb[i], db);
        }
        repaint();
    }

private:
    void timerCallback() override { tick(); }

    KlipProcessor& proc;
    std::atomic<float>* pCeil;
    float level[4] { -100.0f, -100.0f, -100.0f, -100.0f }, hold[4] { -100.0f, -100.0f, -100.0f, -100.0f }, holdTime[4] {};
    float maxDb[4] { -100.0f, -100.0f, -100.0f, -100.0f };
};

class SegmentedChoice : public juce::Component
{
public:
    // cols = 0: one row; otherwise a grid with that many columns
    SegmentedChoice (juce::RangedAudioParameter& p, juce::StringArray labelsIn, int cols = 0)
        : labels (std::move (labelsIn)), nCols (cols > 0 ? cols : labels.size()),
          att (p, [this] (float v) { index = juce::roundToInt (v); repaint(); })
    {
        att.sendInitialUpdate();
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        for (int i = 0; i < labels.size(); ++i)
            if (segRect (i).expanded (3.0f).contains (e.position))
            {
                att.setValueAsCompleteGesture ((float) i);
                return;
            }
    }

    void paint (juce::Graphics& g) override
    {
        for (int i = 0; i < labels.size(); ++i)
        {
            const auto seg = segRect (i);
            if (i == index) { g.setColour (cAccent); g.fillRoundedRectangle (seg, 4.0f); }
            else            { g.setColour (cLineBtn); g.drawRoundedRectangle (seg, 4.0f, 1.0f); }
            g.setColour (i == index ? juce::Colours::black : cText);
            g.setFont (font (13.0f, true));
            g.drawText (labels[i], seg.toNearestInt(), juce::Justification::centred);
        }
    }

private:
    juce::Rectangle<float> segRect (int i) const
    {
        const auto r = getLocalBounds().toFloat().reduced (0.5f);
        const float gap = 6.0f;
        const int rows = (labels.size() + nCols - 1) / nCols;
        const float w = (r.getWidth() - gap * (float) (nCols - 1)) / (float) nCols;
        const float h = (r.getHeight() - gap * (float) (rows - 1)) / (float) rows;
        return { r.getX() + (w + gap) * (float) (i % nCols), r.getY() + (h + gap) * (float) (i / nCols), w, h };
    }

    juce::StringArray labels;
    int nCols;
    int index = 0;
    juce::ParameterAttachment att;
};

// "< 50 ms >": click the arrows (or use the wheel) to step, click the text for the full list.
class StepChoice : public juce::Component
{
public:
    explicit StepChoice (juce::RangedAudioParameter& p)
        : labels (dynamic_cast<juce::AudioParameterChoice&> (p).choices),
          att (p, [this] (float v) { index = juce::roundToInt (v); repaint(); })
    {
        att.sendInitialUpdate();
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (e.x < 28)                   step (-1);
        else if (e.x > getWidth() - 28) step (1);
        else
        {
            juce::PopupMenu m;
            for (int i = 0; i < labels.size(); ++i)
                m.addItem (i + 1, labels[i], true, i == index);
            m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this),
                             [this] (int r) { if (r > 0) att.setValueAsCompleteGesture ((float) (r - 1)); });
        }
    }

    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& d) override
    {
        if (d.deltaY != 0.0f) step (d.deltaY > 0.0f ? 1 : -1);
    }

    void paint (juce::Graphics& g) override
    {
        const auto r = getLocalBounds().toFloat();
        g.setColour (cLineBtn);
        g.drawRoundedRectangle (r.reduced (0.5f), 4.0f, 1.0f);
        g.setColour (cDim);
        const float cy = r.getCentreY();
        juce::Path a, b;
        a.startNewSubPath (17.0f, cy - 4.0f); a.lineTo (12.0f, cy); a.lineTo (17.0f, cy + 4.0f);
        b.startNewSubPath (r.getRight() - 17.0f, cy - 4.0f); b.lineTo (r.getRight() - 12.0f, cy); b.lineTo (r.getRight() - 17.0f, cy + 4.0f);
        g.strokePath (a, juce::PathStrokeType (1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.strokePath (b, juce::PathStrokeType (1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour (cText);
        g.setFont (font (14.0f, true));
        g.drawText (labels[juce::jlimit (0, labels.size() - 1, index)], r.toNearestInt(), juce::Justification::centred);
    }

private:
    void step (int d) { att.setValueAsCompleteGesture ((float) juce::jlimit (0, labels.size() - 1, index + d)); }

    juce::StringArray labels;
    int index = 0;
    juce::ParameterAttachment att;
};

// The link between the Input and Output knobs: a chain icon on a short line, clicked to switch Link on and off.
class LinkBracket : public juce::Component
{
public:
    explicit LinkBracket (juce::RangedAudioParameter& p)
        : att (p, [this] (float v) { on = v > 0.5f; repaint(); })
    {
        att.sendInitialUpdate();
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
    }

    void mouseDown (const juce::MouseEvent&) override { att.setValueAsCompleteGesture (on ? 0.0f : 1.0f); }
    void mouseEnter (const juce::MouseEvent&) override { hover = true; repaint(); }
    void mouseExit (const juce::MouseEvent&) override { hover = false; repaint(); }

    void paint (juce::Graphics& g) override
    {
        const auto col = on ? cAccent : (hover ? cDim : cLineBtn);
        const float w = (float) getWidth(), cx = w * 0.5f, cy = (float) getHeight() * 0.5f;
        g.setColour (col);
        g.fillRect (2.0f, cy - 0.8f, cx - 13.0f - 2.0f, 1.6f);                 // line to the Input knob
        g.fillRect (cx + 13.0f, cy - 0.8f, w - 2.0f - (cx + 13.0f), 1.6f);     // line to the Output knob

        g.setColour (cBg);
        g.fillRoundedRectangle (cx - 13.0f, cy - 8.0f, 26.0f, 16.0f, 4.0f);
        g.setColour (col);
        g.drawRoundedRectangle (cx - 12.5f, cy - 7.5f, 25.0f, 15.0f, 4.0f, 1.0f);
        g.drawRoundedRectangle (cx - 8.0f, cy - 3.5f, 9.0f, 7.0f, 3.5f, 1.6f);
        g.drawRoundedRectangle (cx - 1.0f, cy - 3.5f, 9.0f, 7.0f, 3.5f, 1.6f);
    }

private:
    bool on = false, hover = false;
    juce::ParameterAttachment att;
};

// Double-click the number under a knob and type an exact value ("-3.1", "-3,1 dB", "50 %"): Return sets it, Esc cancels.
class ValueEdit : public juce::Component
{
public:
    explicit ValueEdit (juce::Slider& s) : slider (s)
    {
        edit.setJustification (juce::Justification::centred);
        edit.setFont (font (13.0f, true));
        edit.setColour (juce::TextEditor::backgroundColourId, cBg);
        edit.setColour (juce::TextEditor::textColourId, cAccent);
        edit.setColour (juce::TextEditor::outlineColourId, cAccent);
        edit.setColour (juce::TextEditor::focusedOutlineColourId, cAccent);
        edit.setColour (juce::CaretComponent::caretColourId, cAccent);
        edit.setColour (juce::TextEditor::highlightColourId, cAccent.withAlpha (0.3f));
        edit.setIndents (2, 1);
        edit.setInputRestrictions (10, "0123456789.,-+dBb% ");
        edit.onReturnKey = [this] { commit(); };
        edit.onEscapeKey = [this] { stop(); };
        edit.onFocusLost = [this] { if (editing) commit(); };
        edit.setVisible (false);
        addChildComponent (edit);
    }

    void resized() override { edit.setBounds (getLocalBounds()); }

    void mouseDoubleClick (const juce::MouseEvent&) override
    {
        if (! slider.isEnabled()) return;                       // the Output knob is locked while Link is on
        editing = true;
        edit.setText (juce::String (slider.getValue(), 1), false);
        edit.setVisible (true);
        edit.grabKeyboardFocus();
        edit.selectAll();
    }

private:
    void commit()
    {
        auto t = edit.getText().trim().replace (",", ".").replace ("dB", "").replace ("db", "").replace ("%", "").trim();
        if (t.containsAnyOf ("0123456789"))
            slider.setValue (juce::jlimit (slider.getMinimum(), slider.getMaximum(), t.getDoubleValue()), juce::sendNotificationSync);
        stop();
    }
    void stop()
    {
        editing = false;
        edit.setVisible (false);
        getParentComponent()->repaint();
    }

    juce::Slider& slider;
    juce::TextEditor edit;
    bool editing = false;
};

class LogoLink : public juce::Component
{
public:
    LogoLink() { setMouseCursor (juce::MouseCursor::PointingHandCursor); }
    void mouseUp (const juce::MouseEvent& e) override
    {
        if (e.mouseWasClicked() && contains (e.getPosition()))
            juce::URL ("https://loopcult.com").launchInDefaultBrowser();
    }
};

// ---------------------------------------------------------------------------

KlipEditor::KlipEditor (KlipProcessor& p)
    : AudioProcessorEditor (&p), proc (p), look (std::make_unique<KlipLook>())
{
    setLookAndFeel (look.get());
    logo = juce::ImageCache::getFromMemory (BinaryData::logo_png, BinaryData::logo_pngSize);

    scope = std::make_unique<ScopeView> (proc);
    meters = std::make_unique<MeterView> (proc);
    logoLink = std::make_unique<LogoLink>();
    addAndMakeVisible (*scope);
    addAndMakeVisible (*meters);
    addAndMakeVisible (*logoLink);

    auto& st = proc.apvts;
    static const char* ids[numKnobs] = { "gainIn", "gainOut", "ceiling", "mix" };
    static const juce::Colour colours[numKnobs] = { juce::Colour (0xff5ee0c1), juce::Colour (0xff5b84e8), juce::Colour (0xffe0475a), juce::Colour (0xffe3c447) };
    for (int i = 0; i < numKnobs; ++i)
    {
        auto& s = knob[i];
        s.setColour (juce::Slider::rotarySliderFillColourId, colours[i]);
        s.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        s.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        s.setRotaryParameters (juce::MathConstants<float>::pi * 1.25f, juce::MathConstants<float>::pi * 2.75f, true);
        s.setTextValueSuffix (i == 3 ? " %" : " dB");
        s.onValueChange = [this] { repaint(); };
        addAndMakeVisible (s);
        knobAtt[i] = std::make_unique<SliderAtt> (st, ids[i], s);
        valueEdit[i] = std::make_unique<ValueEdit> (s);
        addAndMakeVisible (*valueEdit[i]);
    }

    viewSel = std::make_unique<StepChoice> (*st.getParameter ("view"));
    typeSel = std::make_unique<SegmentedChoice> (*st.getParameter ("type"), juce::StringArray { "Hard", "Tanh", "Atan", "Cubic", "Sine", "Fold" });
    osSel   = std::make_unique<SegmentedChoice> (*st.getParameter ("os"), juce::StringArray { "Off", "2x", "4x", "8x" }, 2);
    linkBracket = std::make_unique<LinkBracket> (*st.getParameter ("link"));
    addAndMakeVisible (*linkBracket);
    addAndMakeVisible (*viewSel);
    addAndMakeVisible (*typeSel);
    addAndMakeVisible (*osSel);

    bypassBtn.setButtonText ("Bypass");
    freezeBtn.setButtonText ("Freeze");
    freezeBtn.setMouseCursor (juce::MouseCursor::PointingHandCursor);
    addAndMakeVisible (freezeBtn);
    freezeAtt = std::make_unique<ButtonAtt> (st, "freeze", freezeBtn);
    initBtn.setButtonText ("Init");
    initBtn.setClickingTogglesState (false);                    // a plain push button, no state
    initBtn.setMouseCursor (juce::MouseCursor::PointingHandCursor);
    initBtn.onClick = [this] { proc.resetAllToDefaults(); };
    addAndMakeVisible (initBtn);
    bypassBtn.setMouseCursor (juce::MouseCursor::PointingHandCursor);
    addAndMakeVisible (bypassBtn);
    bypassAtt = std::make_unique<ButtonAtt> (st, "bypass", bypassBtn);

    // Link: the output follows the input in the opposite direction, and its knob is locked
    inAtt = std::make_unique<juce::ParameterAttachment> (*st.getParameter ("gainIn"), [this] (float v) { inVal = v; syncLink(); });
    linkAtt = std::make_unique<juce::ParameterAttachment> (*st.getParameter ("link"), [this] (float v) { linkOn = v > 0.5f; syncLink(); });
    linkOn = st.getRawParameterValue ("link")->load() > 0.5f;
    inVal = st.getRawParameterValue ("gainIn")->load();
    syncLink();

    const int startW = juce::jlimit (430, 1720, proc.editorWidth.load());
    setResizable (true, false);
    corner = std::make_unique<juce::ResizableCornerComponent> (this, getConstrainer());
    addAndMakeVisible (*corner);
    setResizeLimits (430, 235, 1720, 940);
    getConstrainer()->setFixedAspectRatio ((double) W / (double) H);
    setSize (startW, juce::roundToInt ((float) startW * (float) H / (float) W));
}

KlipEditor::~KlipEditor()
{
    setLookAndFeel (nullptr);
}

void KlipEditor::syncLink()
{
    auto& st = proc.apvts;
    // linkOn comes from the value the attachment reports: some hosts update the raw value only after the callback, which left
    // the Output knob locked until the Input was moved
    const bool linked = linkOn;
    if (linked)
    {
        auto* o = st.getParameter ("gainOut");
        const float target = -inVal;
        if (std::abs (o->convertFrom0to1 (o->getValue()) - target) > 0.05f)
            o->setValueNotifyingHost (o->convertTo0to1 (target));
    }
    knob[1].setEnabled (! linked);
    repaint();
}

void KlipEditor::refreshForTest() { scope->refresh(); meters->tick(); }

void KlipEditor::resized()
{
    if (corner != nullptr)
        corner->setBounds (getWidth() - 12, getHeight() - 12, 12, 12);

    const int margin = 8;
    meterPanel = { W - margin - 150, headerH + margin, 150, H - headerH - 2 * margin };
    scope->setBounds (margin, headerH + margin, 686, 250);
    meters->setBounds (meterPanel);

    // control row under the scope
    const int barY = headerH + margin + 250 + 6, barH = 30;
    viewSel->setBounds (margin, barY, 120, barH);
    freezeBtn.setBounds (134, barY, 70, barH);
    typeSel->setBounds (216, barY, 478, barH);

    // one block: knobs, link bracket, oversampling
    block = { margin, barY + barH + 6, 686, H - margin - (barY + barH + 6) };
    const int cy = block.getY() + 62;
    for (int i = 0; i < numKnobs; ++i)
    {
        knob[i].setBounds (knobX[i] - 29, cy - 29, 58, 58);
        valueEdit[i]->setBounds (knobX[i] - 45, cy + 29, 90, 16);     // where the number is drawn
    }
    linkBracket->setBounds (knobX[0] + 29, cy - 12, knobX[1] - knobX[0] - 58, 24);
    osSel->setBounds (512, cy - 31, 150, 62);

    bypassBtn.setBounds (W - 16 - 78, 8, 78, 22);
    initBtn.setBounds (W - 16 - 78 - 6 - 62, 8, 62, 22);
    logoLink->setBounds (8, 3, 38, 32);

    if (getWidth() > 0)
        proc.editorWidth = getWidth();
    const auto scaleT = juce::AffineTransform::scale ((float) getWidth() / (float) W);
    std::vector<juce::Component*> kids { scope.get(), meters.get(), viewSel.get(), typeSel.get(), osSel.get(), linkBracket.get(), &bypassBtn, &initBtn, &freezeBtn, logoLink.get() };
    for (auto& k : knob) kids.push_back (&k);
    for (auto& v : valueEdit) kids.push_back (v.get());
    for (auto* c : kids) c->setTransform (scaleT);
}

void KlipEditor::paint (juce::Graphics& g)
{
    g.fillAll (cBg);
    g.addTransform (juce::AffineTransform::scale ((float) getWidth() / (float) W));

    g.setColour (cHeader);
    g.fillRect (0, 0, W, headerH);
    g.setColour (juce::Colours::black.withAlpha (0.45f));
    g.fillRect (0, headerH, W, 2);
    if (logo.isValid())
    {
        g.setColour (juce::Colours::white);
        g.drawImage (logo, juce::Rectangle<float> (12.0f, 9.0f, 28.0f, 20.0f), juce::RectanglePlacement::centred, true);
    }
    g.setColour (cText);
    g.setFont (font (19.0f, true));
    g.drawText ("Klip", 48, 0, 200, headerH, juce::Justification::centredLeft);

    // the version, quiet next to the name, so people can tell which one is installed (it comes from project(... VERSION ...) in CMake)
    juce::GlyphArrangement ga;
    ga.addLineOfText (font (19.0f, true), "Klip", 0.0f, 0.0f);
    g.setColour (cDim);
    g.setFont (font (11.0f));
    g.drawText ("v" KLIP_VERSION, 48 + juce::roundToInt (ga.getBoundingBox (0, -1, true).getWidth()) + 8, 3, 80, headerH, juce::Justification::centredLeft);

    // meter panel and the combined knob block
    for (auto r : { meterPanel, block })
    {
        g.setColour (cTile);
        g.fillRoundedRectangle (r.toFloat(), 4.0f);
        g.setColour (cTileEdge);
        g.drawRoundedRectangle (r.toFloat().reduced (0.5f), 4.0f, 1.0f);
    }

    // names above, values below each knob
    static const char* names[numKnobs] = { "Input", "Output", "Ceiling", "Mix" };
    const int cy = block.getY() + 62;
    for (int i = 0; i < numKnobs; ++i)
    {
        g.setColour (i == 1 && ! knob[1].isEnabled() ? cDim : cText);
        g.setFont (font (14.0f));
        g.drawText (names[i], knobX[i] - 40, cy - 29 - 18, 80, 16, juce::Justification::centred);
        g.setFont (font (13.0f));
        g.drawText (knob[i].getTextFromValue (knob[i].getValue()), knobX[i] - 45, cy + 29, 90, 16, juce::Justification::centred);
    }

    // dividers: the linked pair | ceiling and mix | oversampling
    g.setColour (cTileEdge);
    for (int x : { 252, 484 })
        g.fillRect (x, block.getY() + 16, 1, block.getHeight() - 32);

    g.setColour (cDim);
    g.setFont (font (13.0f));
    g.drawText ("Oversampling", 512, block.getY() + 10, 150, 18, juce::Justification::centred);
}
