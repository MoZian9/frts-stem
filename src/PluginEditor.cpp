#include "PluginEditor.h"
#include <BinaryData.h>

namespace frts
{
namespace
{
    constexpr int barH = 54, readH = 112, jobsH = 58, srcH = 78, footH = 30;
    constexpr int pad = 18;

    juce::String ar (const char* utf8) { return juce::String::fromUTF8 (utf8); }

    juce::Font font (float h, bool bold = false)
    {
        return juce::Font (juce::FontOptions ("Segoe UI", h, bold ? juce::Font::bold : juce::Font::plain));
    }

    juce::Font mono (float h, bool bold = false)
    {
        return juce::Font (juce::FontOptions ("Consolas", h, bold ? juce::Font::bold : juce::Font::plain));
    }
}

Editor::Editor (Processor& p)
    : juce::AudioProcessorEditor (&p), proc (p)
{
    mark = juce::ImageFileFormat::loadFrom (BinaryData::mark_png, BinaryData::mark_pngSize);
    setSize (900, 560);
    setResizable (true, false);
    setResizeLimits (900, 560, 900, 560);
    startTimerHz (12);
}

Theme Editor::theme() const { return useLight() ? Theme::light() : Theme::dark(); }

bool Editor::useLight() const
{
    const int choice = proc.themeChoice.load();
    if (choice == 2) return true;
    if (choice == 1) return false;
    return ! juce::Desktop::getInstance().isDarkModeActive();
}

void Editor::text (juce::Graphics& g, const juce::String& s, juce::Rectangle<int> r,
                   float h, juce::Colour c, juce::Justification j, bool bold)
{
    g.setColour (c);
    g.setFont (font (h, bold));
    g.drawText (s, r, j, false);
}

void Editor::paint (juce::Graphics& g)
{
    const auto t = theme();
    g.fillAll (t.win);

    auto area = getLocalBounds();
    paintBar (g, area.removeFromTop (barH));
    paintReadouts (g, area.removeFromTop (readH));
    paintJobs (g, area.removeFromTop (jobsH));
    paintSource (g, area.removeFromTop (srcH));
    auto foot = area.removeFromBottom (footH);
    if (proc.hasStems())
        paintStems (g, area);
    else
        paintEmptyStems (g, area);
    paintFooter (g, foot);

    paintUpdate (g, getLocalBounds().withTrimmedBottom (footH));

    g.setColour (t.border);
    g.drawRect (getLocalBounds(), 1);
}

void Editor::paintBar (juce::Graphics& g, juce::Rectangle<int> r)
{
    const auto t = theme();
    g.setColour (t.hair);
    g.fillRect (r.getX(), r.getBottom() - 1, r.getWidth(), 1);

    // the accent rule sits under the mark, at the start edge
    const int markH = 30;
    if (mark.isValid())
    {
        auto m = juce::Rectangle<float> ((float) (r.getRight() - pad - 22), (float) (r.getY() + 8), 0.0f, (float) markH);
        m.setWidth (markH * (float) mark.getWidth() / (float) mark.getHeight());
        m.setX ((float) (r.getRight() - pad) - m.getWidth());
        g.drawImage (mark, m);
        g.setColour (t.accent);
        g.fillRect (juce::Rectangle<float> (m.getX(), (float) r.getBottom() - 2.0f, m.getWidth(), 2.0f));

        // product name, set beside the mark
        auto nameArea = juce::Rectangle<int> ((int) m.getX() - 190, r.getY(), 172, r.getHeight());
        text (g, "FRTS Stem", nameArea, 17.0f, t.text, juce::Justification::centredRight, true);
    }

    // theme selector: follow / dark / light
    const int cellW = 34, cellH = 27;
    int x = r.getX() + pad;
    for (int i = 0; i < 3; ++i)
    {
        themeArea[i] = juce::Rectangle<int> (x + i * cellW, r.getY() + (barH - cellH) / 2, cellW, cellH);
        const bool on = proc.themeChoice.load() == i;
        g.setColour (on ? t.tabOn : t.panel);
        g.fillRoundedRectangle (themeArea[i].toFloat(), 5.0f);
        g.setColour (on ? t.border : t.hair);
        g.drawRoundedRectangle (themeArea[i].toFloat().reduced (0.5f), 5.0f, 1.0f);
    }
    // glyphs: A (auto) / moon / sun drawn as simple shapes
    for (int i = 0; i < 3; ++i)
    {
        auto c = themeArea[i].toFloat().getCentre();
        const auto col = proc.themeChoice.load() == i ? t.text : t.textDim;
        g.setColour (col);
        if (i == 0)
        {
            text (g, "A", themeArea[i].expanded (0), 11.5f, col, juce::Justification::centred, true);
        }
        else if (i == 1)
        {
            juce::Path p;
            p.addCentredArc (c.x, c.y, 6.0f, 6.0f, 0.0f, 0.6f, 5.4f, true);
            g.strokePath (p, juce::PathStrokeType (1.6f));
        }
        else
        {
            g.fillEllipse (c.x - 3.5f, c.y - 3.5f, 7.0f, 7.0f);
            g.drawEllipse (c.x - 6.5f, c.y - 6.5f, 13.0f, 13.0f, 1.2f);
        }
    }

    // the names live only under the cursor: no permanent words on the control
    if (hoverTheme >= 0 && hoverTheme < 3)
    {
        const char* names[3] = { u8"تلقائي", u8"غامق", u8"فاتح" };
        const auto label = ar (names[hoverTheme]);
        const auto f = font (10.5f, true);
        const int w = (int) f.getStringWidthFloat (label) + 16;
        auto chip = themeArea[hoverTheme];
        auto tip = juce::Rectangle<int> (chip.getCentreX() - w / 2, chip.getBottom() + 4, w, 20);

        juce::Path tp;
        tp.addRoundedRectangle (tip.toFloat(), 5.0f);
        g.setColour (t.panelAlt);
        g.fillPath (tp);
        g.setColour (t.hair);
        g.drawRoundedRectangle (tip.toFloat().reduced (0.5f), 5.0f, 1.0f);
        text (g, label, tip, 10.5f, t.text, juce::Justification::centred, true);
    }
}

void Editor::paintReadouts (juce::Graphics& g, juce::Rectangle<int> r)
{
    const auto t = theme();
    g.setColour (t.hair);
    g.fillRect (r.getX(), r.getBottom() - 1, r.getWidth(), 1);

    const auto a = proc.getAnalysis();
    const int colW = r.getWidth() / 3;

    struct Item { const char* label; juce::String value; juce::String unit; juce::String sub; };
    juce::String bpmText = proc.isAnalysing() ? ar (u8"—") : juce::String (a.bpm, 1);
    if (a.bpm <= 0.0 && ! proc.isAnalysing()) bpmText = ar (u8"—");

    juce::String keyText = ar (u8"—");
    if (a.valid)
        keyText = juce::String (keyName (a.keyIndex, a.minor)) + (a.minor ? ar (u8" min") : ar (u8" maj"));

    juce::String dur = ar (u8"—");
    if (proc.hasAudio())
    {
        const int s = (int) (proc.loadedSeconds() + 0.5);
        dur = juce::String (s / 60) + ":" + juce::String (s % 60).paddedLeft ('0', 2);
    }

    const Item items[3] = {
        { u8"السرعة", bpmText, "BPM", a.valid ? (ar (u8"ثقة ") + juce::String ((int) (a.tempoConfidence * 100)) + "%") : juce::String() },
        { u8"المقام", keyText, a.valid ? juce::String (a.minor ? 11 : 8) + "A" : juce::String(), a.valid ? (ar (u8"ثقة ") + juce::String ((int) (a.keyConfidence * 100)) + "%") : juce::String() },
        { u8"المدة", dur, proc.hasAudio() ? juce::String (proc.loadedSeconds() > 0 ? "44.1 kHz" : "") : juce::String(), proc.hasAudio() ? proc.loadedMeta() : juce::String() }
    };

    for (int i = 0; i < 3; ++i)
    {
        auto c = r.withTrimmedLeft (i * colW).withWidth (colW).reduced (pad, 0);
        if (i > 0)
        {
            g.setColour (t.hair);
            g.fillRect (c.getX() - pad, r.getY() + 10, 1, r.getHeight() - 20);
        }
        auto inner = c.withTrimmedTop (12).withTrimmedBottom (12);
        text (g, ar (items[i].label), inner.removeFromTop (16), 11.5f, t.textMute, juce::Justification::centredRight, true);

        auto valueRow = inner.removeFromTop (48);
        auto unitArea = valueRow.removeFromLeft (58);
        text (g, items[i].value, valueRow, 40.0f, t.text, juce::Justification::centredRight, true);
        if (items[i].unit.isNotEmpty())
            text (g, items[i].unit, unitArea, 11.0f, t.textDim, juce::Justification::centredLeft, true);
        if (items[i].sub.isNotEmpty())
            text (g, items[i].sub, inner.removeFromTop (15), 10.5f, t.textMute, juce::Justification::centredRight);
    }
}

void Editor::paintJobs (juce::Graphics& g, juce::Rectangle<int> r)
{
    const auto t = theme();
    auto row = r.reduced (pad, 0).withTrimmedTop (11).withHeight (34);

    text (g, ar (u8"الشغل"), row.removeFromRight (56), 11.0f, t.textMute, juce::Justification::centredRight, true);

    const int tabW = 98;
    int x = row.getRight() - 4;
    for (int i = 2; i >= 0; --i)
    {
        tabArea[i] = juce::Rectangle<int> (x - tabW, row.getY(), tabW, row.getHeight());
        x -= tabW;
    }

    auto seg = juce::Rectangle<int> (tabArea[0].getX(), row.getY(), tabW * 3 + 8, row.getHeight());
    g.setColour (t.panel);
    g.fillRoundedRectangle (seg.toFloat(), 7.0f);
    g.setColour (t.hair);
    g.drawRoundedRectangle (seg.toFloat().reduced (0.5f), 7.0f, 1.0f);

    const char* labels[3] = { u8"الاتنين", u8"ستيمات", u8"سرعة ومقام" };
    for (int i = 0; i < 3; ++i)
    {
        const bool on = proc.activeTab.load() == i;
        if (on)
        {
            g.setColour (t.tabOn);
            g.fillRoundedRectangle (tabArea[i].toFloat(), 6.0f);
            g.setColour (t.accent);
            g.fillRect (juce::Rectangle<float> ((float) tabArea[i].getX() + 8.0f, (float) tabArea[i].getBottom() - 3.0f,
                                                (float) tabArea[i].getWidth() - 16.0f, 2.0f));
        }
        text (g, ar (labels[i]), tabArea[i], 13.0f, on ? t.text : t.textDim, juce::Justification::centred, on);
    }
}

void Editor::paintSource (juce::Graphics& g, juce::Rectangle<int> r)
{
    const auto t = theme();
    auto row = r.reduced (pad, 0).withTrimmedTop (12).withHeight (56);

    recArea = row.removeFromLeft (176);
    row.removeFromLeft (10);
    dropArea = row.removeFromRight (250);

    fileArea = row.withTrimmedRight (10);

    // drop zone
    juce::Path p;
    p.addRoundedRectangle (dropArea.toFloat(), 9.0f);
    g.setColour (t.panel);
    g.fillPath (p);
    juce::PathStrokeType stroke (1.0f);
    juce::Path dashed;
    const float dashPattern[] = { 4.0f, 3.0f };
    stroke.createDashedStroke (dashed, p, dashPattern, 2, juce::AffineTransform(), 1.0f);
    g.setColour (t.dropBorder);
    g.fillPath (dashed);
    text (g, ar (u8"اسحب البيت هنا"), dropArea.withTrimmedRight (38), 15.0f, t.text, juce::Justification::centredRight, true);
    text (g, "WAV · MP3 · FLAC · AIFF", dropArea.withTrimmedRight (38).withTrimmedTop (18), 9.5f, t.textMute, juce::Justification::centredRight);

    // file chip
    g.setColour (t.panelAlt);
    g.fillRoundedRectangle (fileArea.toFloat(), 9.0f);
    g.setColour (t.hair);
    g.drawRoundedRectangle (fileArea.toFloat().reduced (0.5f), 9.0f, 1.0f);
    playArea = fileArea.removeFromLeft (52);
    if (proc.hasAudio())
    {
        auto btn = playArea.withSizeKeepingCentre (34, 34);
        g.setColour (t.panel);
        g.fillEllipse (btn.toFloat());
        g.setColour (proc.isPlaying() ? t.accent : t.hair);
        g.drawEllipse (btn.toFloat().reduced (0.5f), 1.0f);

        if (proc.isPlaying())
        {
            g.setColour (t.accent);
            g.fillRect ((float) btn.getCentreX() - 4.0f, (float) btn.getCentreY() - 4.5f, 2.5f, 9.0f);
            g.fillRect ((float) btn.getCentreX() + 1.5f, (float) btn.getCentreY() - 4.5f, 2.5f, 9.0f);
        }
        else
        {
            juce::Path tri;
            tri.addTriangle ((float) btn.getCentreX() - 2.5f, (float) btn.getCentreY() - 4.5f,
                             (float) btn.getCentreX() - 2.5f, (float) btn.getCentreY() + 4.5f,
                             (float) btn.getCentreX() + 5.0f, (float) btn.getCentreY());
            g.setColour (t.text);
            g.fillPath (tri);
        }

        text (g, proc.loadedName(), fileArea.reduced (8, 0).withTrimmedTop (10).withHeight (18), 14.0f, t.text, juce::Justification::centredRight, true);
        text (g, proc.loadedMeta(), fileArea.reduced (8, 0).withTrimmedTop (31).withHeight (15), 11.0f, t.textMute, juce::Justification::centredRight);
    }

    // record button
    g.setColour (t.panelAlt);
    g.fillRoundedRectangle (recArea.toFloat(), 9.0f);
    g.setColour (t.hair);
    g.drawRoundedRectangle (recArea.toFloat().reduced (0.5f), 9.0f, 1.0f);
    g.setColour (t.accent);
    g.fillEllipse ((float) recArea.getX() + 22.0f, (float) recArea.getCentreY() - 3.5f, 7.0f, 7.0f);
    text (g, ar (u8"سجّل من البرنامج"), recArea.withTrimmedLeft (40), 14.0f, t.text, juce::Justification::centred, true);
}

void Editor::paintEmptyStems (juce::Graphics& g, juce::Rectangle<int> r)
{
    // nothing is drawn here until there is something real to show:
    // no placeholder rows, no dead controls
    const auto t = theme();
    pickButton = {};

    if (proc.hasAudio())
    {
        const int state = proc.stemsState();

        if (state == Processor::separatingStems)
        {
            auto area = r.reduced (pad, 0);
            auto mid = area.withSizeKeepingCentre (juce::jmin (area.getWidth(), 460), 74);
            auto label = mid.removeFromTop (24);
            text (g, ar (u8"بيفصل الستيمات"), label, 13.0f, t.text, juce::Justification::centred, true);
            mid.removeFromTop (12);

            auto bar = mid.removeFromTop (6).reduced (0, 0);
            juce::Path bp;
            bp.addRoundedRectangle (bar.toFloat(), 3.0f);
            g.setColour (t.panelAlt);
            g.fillPath (bp);

            const float p = juce::jlimit (0.0f, 1.0f, proc.separationProgress());
            if (p > 0.001f)
            {
                juce::Path fp;
                fp.addRoundedRectangle (bar.toFloat().withWidth (juce::jmax (6.0f, (float) bar.getWidth() * p)), 3.0f);
                g.setColour (t.accent);
                g.fillPath (fp);
            }

            mid.removeFromTop (14);
            text (g, juce::String ((int) (p * 100.0f)) + "%", mid.removeFromTop (18), 11.0f, t.textMute, juce::Justification::centred);
            return;
        }

        if (state == Processor::stemsFailed)
        {
            g.setColour (t.textMute);
            g.setFont (font (12.0f));
            const auto why = proc.separationError();
            auto msg = ar (u8"الفصل ماقدرش يكمل");

            if (why.containsIgnoreCase ("runtime"))
                msg = ar (u8"ملف التشغيل ناقص، سطّب البلاجن تاني");
            else if (why.containsIgnoreCase ("model"))
                msg = ar (u8"الموديل مش موجود");
            g.drawText (msg, r.reduced (pad, 0), juce::Justification::centred, false);
            return;
        }

        g.setColour (t.textMute);
        g.setFont (font (13.0f));
        g.drawText (ar (u8"مفيش ستيمات لسه"), r.reduced (pad, 0), juce::Justification::centred, false);
        return;
    }

    auto box = r.reduced (pad, 8).withSizeKeepingCentre (juce::jmin (r.getWidth() - 2 * pad, 560),
                                                         juce::jmin (r.getHeight() - 16, 210));
    juce::Path p;
    p.addRoundedRectangle (box.toFloat(), 16.0f);
    g.setColour (t.panel);
    g.fillPath (p);
    g.setColour (t.hair);
    g.drawRoundedRectangle (box.toFloat().reduced (0.5f), 16.0f, 1.0f);

    auto inner = box.reduced (26, 20);
    text (g, ar (u8"حمّل بيت واعرف سرعته ومقامه"), inner.removeFromTop (26), 16.0f, t.text, juce::Justification::centred, true);
    inner.removeFromTop (14);

    auto btn = inner.removeFromTop (50).withSizeKeepingCentre (210, 50);
    g.setColour (t.accent);
    g.fillRoundedRectangle (btn.toFloat(), 11.0f);
    text (g, ar (u8"اختار ملف"), btn, 16.0f, juce::Colours::white, juce::Justification::centred, true);
    pickButton = btn;

    inner.removeFromTop (14);
    text (g, ar (u8"أو اسحب الملف على النافذة"), inner.removeFromTop (20), 12.0f, t.textMute, juce::Justification::centred);
}

void Editor::paintStems (juce::Graphics& g, juce::Rectangle<int> r)
{
    const auto t = theme();
    auto area = r.reduced (pad, 0);

    auto head = area.removeFromTop (28);
    text (g, ar (u8"الستيمات"), head.removeFromRight (72), 12.0f, t.text, juce::Justification::centredRight, true);

    const int rowH = juce::jmin (76, juce::jmax (58, area.getHeight() / 4));

    for (int i = 0; i < StemSeparator::numStems; ++i)
    {
        auto row = area.removeFromTop (rowH);
        g.setColour (t.hair);
        g.fillRect (row.getX(), row.getY(), row.getWidth(), 1);

        auto inner = row.reduced (0, 8);
        auto nameArea = inner.removeFromRight (66);
        auto handle = inner.removeFromLeft (136);

        g.setColour (t.wave[i]);
        g.fillRoundedRectangle ((float) row.getRight() - 1.0f, (float) row.getCentreY() - 14.0f, 3.0f, 28.0f, 2.0f);
        text (g, ar (StemSeparator::stemNameAr (i)), nameArea, 14.0f, t.text, juce::Justification::centredRight, true);

        // play this stem
        auto play = inner.removeFromLeft (36).withSizeKeepingCentre (30, 30);
        const bool thisOne = proc.isPlaying() && proc.previewStem() == i;
        g.setColour (thisOne ? t.accent : t.hair);
        g.drawEllipse (play.toFloat().reduced (0.5f), 1.0f);

        if (thisOne)
        {
            g.setColour (t.accent);
            g.fillRect ((float) play.getCentreX() - 4.5f, (float) play.getCentreY() - 5.0f, 3.0f, 10.0f);
            g.fillRect ((float) play.getCentreX() + 1.5f, (float) play.getCentreY() - 5.0f, 3.0f, 10.0f);
        }
        else
        {
            juce::Path tri;
            tri.addTriangle ((float) play.getCentreX() - 3.0f, (float) play.getCentreY() - 5.0f,
                             (float) play.getCentreX() - 3.0f, (float) play.getCentreY() + 5.0f,
                             (float) play.getCentreX() + 5.5f, (float) play.getCentreY());
            g.setColour (t.textDim);
            g.fillPath (tri);
        }

        inner.removeFromLeft (12);

        // mono / stereo
        auto ms = inner.removeFromLeft (62).withSizeKeepingCentre (62, 20);
        g.setColour (t.panel);
        g.fillRoundedRectangle (ms.toFloat(), 4.0f);
        g.setColour (t.hair);
        g.drawRoundedRectangle (ms.toFloat().reduced (0.5f), 4.0f, 1.0f);
        const bool mono = (i == 0 || i == 2);
        auto msL = ms.removeFromLeft (31);
        text (g, "MONO", msL, 8.0f, mono ? t.text : t.textMute, juce::Justification::centred, true);
        text (g, "STEREO", ms, 8.0f, mono ? t.textMute : t.text, juce::Justification::centred, true);
        inner.removeFromLeft (12);

        // duration
        const int samples = proc.stemBuffer (i).getNumSamples();
        const double secs = proc.rate() > 0.0 ? (double) samples / proc.rate() : 0.0;
        const int whole = (int) (secs + 0.5);
        text (g, juce::String (whole / 60) + ":" + juce::String (whole % 60).paddedLeft ('0', 2),
              inner.removeFromLeft (42), 10.5f, t.textMute, juce::Justification::centredRight);

        // the stem's own waveform
        auto wave = inner.withTrimmedLeft (12).withTrimmedRight (12);
        g.setColour (t.hair);
        g.fillRect (wave.getX(), wave.getCentreY(), wave.getWidth(), 1);

        const auto& pk = proc.stemPeaks (i);
        if (! pk.empty() && wave.getWidth() > 4)
        {
            const float mid  = (float) wave.getCentreY();
            const float half = (float) wave.getHeight() * 0.42f;
            const int   cols = wave.getWidth();
            g.setColour (t.wave[i].withAlpha (0.85f));

            for (int c = 0; c < cols; ++c)
            {
                const auto idx = (size_t) juce::jlimit (0, (int) pk.size() - 1,
                                                        (int) ((float) c / (float) cols * (float) pk.size()));
                const float hgt = juce::jmax (1.0f, pk[idx] * half);
                g.fillRect ((float) (wave.getX() + c), mid - hgt, 1.0f, hgt * 2.0f);
            }
        }

        // drag handle, live
        auto handleBox = handle.withSizeKeepingCentre (handle.getWidth(), 34);
        handleArea[i] = handleBox;
        g.setGradientFill (juce::ColourGradient (t.handleTop, (float) handleBox.getX(), (float) handleBox.getY(),
                                                 t.handleBot, (float) handleBox.getX(), (float) handleBox.getBottom(), false));
        g.fillRoundedRectangle (handleBox.toFloat(), 8.0f);
        g.setColour (t.handleBorder);
        g.drawRoundedRectangle (handleBox.toFloat().reduced (0.5f), 8.0f, 1.0f);

        g.setColour (t.textMute);
        for (int gy = 0; gy < 3; ++gy)
            for (int gx = 0; gx < 2; ++gx)
                g.fillEllipse ((float) handleBox.getRight() - 22.0f + (float) gx * 4.0f,
                               (float) handleBox.getCentreY() - 5.0f + (float) gy * 4.0f, 2.0f, 2.0f);

        text (g, ar (u8"اسحب للبرنامج"), handleBox.withTrimmedRight (26), 11.5f, t.text, juce::Justification::centred, true);
    }
}

void Editor::paintUpdate (juce::Graphics& g, juce::Rectangle<int> r)
{
    updateButton = {};
    const int state = proc.updateState();
    if (state == Processor::updateIdle)
        return;

    const auto t = theme();
    auto card = r.withSizeKeepingCentre (juce::jmin (r.getWidth() - 2 * pad, 520), 92)
                  .withTrimmedBottom (10).withY (r.getBottom() - 102);

    juce::Path cp;
    cp.addRoundedRectangle (card.toFloat(), 12.0f);
    g.setColour (t.panelAlt);
    g.fillPath (cp);
    g.setColour (t.hair);
    g.drawRoundedRectangle (card.toFloat().reduced (0.5f), 12.0f, 1.0f);

    auto inner = card.reduced (18, 12);
    auto head = inner.removeFromTop (18);

    g.setColour (t.accent);
    g.fillEllipse ((float) head.getRight() - 6.0f, (float) head.getY() + 5.0f, 6.0f, 6.0f);

    juce::String title, line;
    const auto v = proc.updateVersion();

    switch (state)
    {
        case Processor::updateAvailable:   title = ar (u8"تحديث جاهز"); break;
        case Processor::updateDownloading: title = ar (u8"بينزّل التحديث"); break;
        case Processor::updateDownloaded:  title = ar (u8"التحديث اتنزّل"); break;
        default:                           title = ar (u8"التحديث مش تمام"); break;
    }

    text (g, title, head.withTrimmedRight (14), 13.0f, t.text, juce::Justification::centredRight, true);
    if (v.isNotEmpty())
        text (g, v, head, 9.5f, t.textMute, juce::Justification::centredLeft);

    inner.removeFromTop (6);

    if (state == Processor::updateAvailable)
        line = ar (u8"بينزل في الخلفية، وشغلك بيكمل");
    else if (state == Processor::updateDownloading)
        line = juce::String ((int) (proc.updateProgress() * 100.0f)) + "%";
    else if (state == Processor::updateDownloaded)
        line = ar (u8"هيتفعّل لما تقفل البرنامج وتفتحه تاني");
    else
        line = proc.updateNote();

    if (state == Processor::updateDownloading)
    {
        auto bar = inner.removeFromTop (8);
        juce::Path bp;
        bp.addRoundedRectangle (bar.toFloat(), 4.0f);
        g.setColour (t.panel);
        g.fillPath (bp);

        const float p = juce::jlimit (0.0f, 1.0f, proc.updateProgress());
        if (p > 0.001f)
        {
            juce::Path fp;
            fp.addRoundedRectangle (bar.toFloat().withWidth (juce::jmax (8.0f, (float) bar.getWidth() * p)), 4.0f);
            g.setColour (t.accent);
            g.fillPath (fp);
        }
        inner.removeFromTop (6);
    }

    text (g, line, inner.removeFromTop (16), 10.5f, t.textMute, juce::Justification::centredRight);

    auto btnRow = inner.removeFromTop (28);
    auto btn = btnRow.removeFromRight (120).withSizeKeepingCentre (120, 28);
    const bool canAct = (state == Processor::updateAvailable);
    g.setColour (canAct ? t.accent : t.panel);
    g.fillRoundedRectangle (btn.toFloat(), 7.0f);
    g.setColour (canAct ? t.accent : t.hair);
    g.drawRoundedRectangle (btn.toFloat().reduced (0.5f), 7.0f, 1.0f);
    text (g, canAct ? ar (u8"نزّله دلوقتي") : ar (u8"تمام"), btn, 11.5f,
          canAct ? juce::Colours::white : t.text, juce::Justification::centred, true);
    updateButton = btn;
}

void Editor::paintFooter (juce::Graphics& g, juce::Rectangle<int> r)
{
    const auto t = theme();
    g.setColour (t.hair);
    g.fillRect (r.getX(), r.getY(), r.getWidth(), 1);
    text (g, ar (u8"الفصل تم على جهازك · مفيش سيرفر"), r.reduced (pad, 0), 10.5f, t.textMute, juce::Justification::centredLeft);
    text (g, "v" + juce::String (Processor::version) + " · VST3", r.reduced (pad, 0), 10.5f, t.textMute, juce::Justification::centredRight);
}

void Editor::resized() {}

void Editor::mouseMove (const juce::MouseEvent& e)
{
    const auto p = e.getPosition();
    int hover = -1;
    for (int i = 0; i < 3; ++i)
        if (themeArea[i].contains (p)) hover = i;

    if (hover != hoverTheme) { hoverTheme = hover; repaint(); }
}

void Editor::mouseExit (const juce::MouseEvent&)
{
    if (hoverTheme != -1) { hoverTheme = -1; repaint(); }
}

void Editor::mouseDown (const juce::MouseEvent& e)
{
    const auto p = e.getPosition();
    for (int i = 0; i < 3; ++i)
        if (themeArea[i].contains (p)) { proc.themeChoice = i; repaint(); return; }
    for (int i = 0; i < 3; ++i)
        if (tabArea[i].contains (p)) { proc.activeTab = i; repaint(); return; }

    if (updateButton.contains (p))
    {
        if (proc.updateState() == Processor::updateAvailable) proc.startUpdateDownload();
        else proc.dismissUpdate();
        repaint();
        return;
    }

    if (pickButton.contains (p)) { openChooser(); return; }
    if (playArea.contains (p)) { proc.togglePlay(); repaint(); return; }
    if (fileArea.contains (p)) { openChooser(); return; }

    if (proc.hasStems())
    {
        for (int i = 0; i < StemSeparator::numStems; ++i)
            if (handleArea[i].contains (p)) { dragStem = i; return; }
    }
}

void Editor::startDragOut (int stem)
{
    if (! proc.hasStems() || stem < 0 || stem >= StemSeparator::numStems)
        return;

    auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("FRTS Stem");
    dir.createDirectory();

    auto f = dir.getChildFile (juce::String (StemSeparator::stemName (stem)) + ".wav");

    if (auto os = std::unique_ptr<juce::FileOutputStream> (f.createOutputStream()))
    {
        juce::WavAudioFormat fmt;
        std::unique_ptr<juce::AudioFormatWriter> w (
            fmt.createWriterFor (os.get(), proc.rate(), 2, 24, {}, 0));

        if (w != nullptr)
        {
            os.release();
            w->writeFromAudioSampleBuffer (proc.stemBuffer (stem), 0, proc.stemBuffer (stem).getNumSamples());
            w.reset();
            juce::DragAndDropContainer::performExternalDragDropOfFiles (
                juce::StringArray (f.getFullPathName()), false, this);
        }
    }
}

void Editor::mouseDrag (const juce::MouseEvent& e)
{
    if (dragStem < 0)
        return;

    if (e.getDistanceFromDragStart() > 6)
    {
        const int stem = dragStem;
        dragStem = -1;
        startDragOut (stem);
    }
}

void Editor::mouseUp (const juce::MouseEvent&)
{
    dragStem = -1;
}

void Editor::openChooser()
{
    chooser.launchAsync (juce::FileBrowserComponent::openMode
                             | juce::FileBrowserComponent::canSelectFiles,
                         [this] (const juce::FileChooser& fc)
                         {
                             const auto f = fc.getResult();
                             if (f.existsAsFile())
                             {
                                 proc.loadFile (f);
                                 proc.startSeparation();
                                 repaint();
                             }
                         });
}

bool Editor::isInterestedInFileDrag (const juce::StringArray& files)
{
    for (auto& f : files)
        if (f.endsWithIgnoreCase (".wav") || f.endsWithIgnoreCase (".mp3")
            || f.endsWithIgnoreCase (".flac") || f.endsWithIgnoreCase (".aiff")
            || f.endsWithIgnoreCase (".aif"))
            return true;
    return false;
}

void Editor::filesDropped (const juce::StringArray& files, int, int)
{
    if (files.isEmpty()) return;
    proc.loadFile (juce::File (files[0]));
    proc.startSeparation();
    repaint();
}

void Editor::timerCallback()
{
    if (proc.isAnalysing() || proc.isPlaying()
        || proc.stemsState() == Processor::separatingStems
        || proc.updateState() == Processor::updateDownloading) repaint();
}
}
