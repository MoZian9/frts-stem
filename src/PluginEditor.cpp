#include "PluginEditor.h"
#include <BinaryData.h>

namespace frts
{
namespace
{
    constexpr int barH = 64, readH = 130, jobsH = 62, srcH = 88, footH = 34;
    constexpr int pad = 20;

    juce::String ar (const char* utf8) { return juce::String::fromUTF8 (utf8); }

    juce::Font font (float h, bool bold = false)
    {
        return juce::Font (juce::FontOptions ("Segoe UI", h, bold ? juce::Font::bold : juce::Font::plain));
    }

    juce::String mmss (double seconds)
    {
        const int whole = (int) (seconds + 0.5);
        return juce::String (whole / 60) + ":" + juce::String (whole % 60).paddedLeft ('0', 2);
    }
}

Editor::Editor (Processor& p)
    : juce::AudioProcessorEditor (&p), proc (p)
{
    mark = juce::ImageFileFormat::loadFrom (BinaryData::mark_png, BinaryData::mark_pngSize);
    cherries = juce::ImageFileFormat::loadFrom (BinaryData::cherries_png, BinaryData::cherries_pngSize);
    setSize (960, 600);
    // One fixed design, in logical pixels. A host that scales plugin windows
    // (Cubase does) scales the whole editor; a host that offers a resize grip
    // must not be given one that does nothing.
    setResizable (false, false);

    melody = std::make_unique<MelodyPanel> (p);
    addChildComponent (*melody);
    melody->setVisible (false);

    match = std::make_unique<MatchPanel> (p);
    addChildComponent (*match);
    match->setVisible (false);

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

    // every hit area is rebuilt each frame, so a control that is not on screen
    // cannot be clicked where it used to be
    dropArea = {}; fileArea = {}; recArea = {}; playArea = {}; clearButton = {}; pickButton = {}; checkButton = {}; infoButton = {}; resetButton = {};
    for (int i = 0; i < StemSeparator::numStems; ++i) { handleArea[i] = {}; msArea[i] = {}; stemPlayArea[i] = {}; saveArea[i] = {}; }

    const int tab = proc.activeTab.load();

    auto area = getLocalBounds();
    paintBar (g, area.removeFromTop (barH));
    paintJobs (g, area.removeFromTop (jobsH));
    auto foot = area.removeFromBottom (footH);

    if (tab == 4)
    {
        // the matching workspace paints itself; it owns every control in it
        if (melody != nullptr) melody->setVisible (false);
        if (match != nullptr)
        {
            match->setBounds (area);
            match->setVisible (true);
        }
    }
    else if (tab == 3)
    {
        // the melody workspace paints itself; it owns every control in it
        if (match != nullptr) match->setVisible (false);
        if (melody != nullptr)
        {
            melody->setBounds (area);
            melody->setVisible (true);
        }
    }
    else if (tab == 2)
    {
        if (melody != nullptr) melody->setVisible (false);
        if (match != nullptr) match->setVisible (false);
        paintReadouts (g, area, true);
    }
    else
    {
        if (melody != nullptr) melody->setVisible (false);
        if (match != nullptr) match->setVisible (false);

        // the stems-only tab is the separation workspace: no tempo/key strip
        if (tab != 1)
            paintReadouts (g, area.removeFromTop (readH), false);

        paintSource (g, area.removeFromTop (srcH));

        if (proc.hasStems())
            paintStems (g, area);
        else
            paintEmptyStems (g, area);
    }

    paintFooter (g, foot);
    paintUpdate (g, getLocalBounds().withTrimmedBottom (footH));

    if (infoOpen)
        paintInfoCard (g);

    g.setColour (t.border);
    g.drawRect (getLocalBounds(), 1);

    paintDragHint (g);

}

void Editor::paintBar (juce::Graphics& g, juce::Rectangle<int> r)
{
    const auto t = theme();
    g.setColour (t.hair);
    g.fillRect (r.getX(), r.getBottom() - 1, r.getWidth(), 1);

    // the accent rule sits under the mark, at the start edge
    const int markH = 40;
    if (mark.isValid())
    {
        auto m = juce::Rectangle<float> ((float) (r.getRight() - pad - 22), (float) (r.getY() + 8), 0.0f, (float) markH);
        m.setWidth (markH * (float) mark.getWidth() / (float) mark.getHeight());
        m.setX ((float) (r.getRight() - pad) - m.getWidth());
        g.drawImage (mark, m);
        g.setColour (t.accent);
        g.fillRect (juce::Rectangle<float> (m.getX(), (float) r.getBottom() - 2.0f, m.getWidth(), 2.0f));

        auto nameArea = juce::Rectangle<int> ((int) m.getX() - 250, r.getY(), 232, r.getHeight());
        text (g, "Bimbo Stem", nameArea, 25.0f, t.text, juce::Justification::centredRight, true);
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

    // the company mark, as an icon next to the theme buttons
    int after = x + 3 * cellW + 10;
    if (cherries.isValid())
    {
        const int h = 26;
        auto ic = juce::Rectangle<int> (after, r.getY() + (barH - h) / 2, h, h);
        infoButton = ic;
        if (infoOpen)
        {
            g.setColour (t.tabOn);
            g.fillRoundedRectangle (ic.toFloat().expanded (4.0f), 6.0f);
        }
        juce::Rectangle<float> m (0.0f, 0.0f, 0.0f, (float) h);
        m.setWidth (h * (float) cherries.getWidth() / (float) cherries.getHeight());
        m.setX ((float) ic.getX());
        m.setY ((float) ic.getY());
        g.drawImage (cherries, m);
        after = ic.getRight() + 12;
    }

    // Reset and re-analyse sit in the open, not behind the card: both are things
    // he reaches for when something looks wrong.
    const int chipH = 26;
    const int chipY = r.getY() + (barH - chipH) / 2;

    resetButton = juce::Rectangle<int> (after, chipY, 62, chipH);
    {
        juce::Path bp;
        bp.addRoundedRectangle (resetButton.toFloat(), 6.0f);
        g.setColour (resetConfirm ? juce::Colours::orange.withAlpha (0.22f) : t.panel);
        g.fillPath (bp);
        g.setColour (resetConfirm ? juce::Colours::orange : t.hair);
        g.drawRoundedRectangle (resetButton.toFloat().reduced (0.5f), 6.0f, 1.0f);
        text (g, resetConfirm ? ar (u8"متأكد؟") : ar (u8"ريست"), resetButton, 12.0f,
              resetConfirm ? juce::Colours::orange : t.text, juce::Justification::centred, true);
    }

    reanalyseButton = {};
    if (proc.hasAudio())
    {
        reanalyseButton = juce::Rectangle<int> (resetButton.getRight() + 8, chipY, 104, chipH);
        juce::Path bp;
        bp.addRoundedRectangle (reanalyseButton.toFloat(), 6.0f);
        g.setColour (t.panel);
        g.fillPath (bp);
        g.setColour (t.hair);
        g.drawRoundedRectangle (reanalyseButton.toFloat().reduced (0.5f), 6.0f, 1.0f);
        text (g, proc.isAnalysing() ? ar (u8"بيحسب…") : ar (u8"احسب تاني"), reanalyseButton, 12.0f,
              proc.isAnalysing() ? t.textDim : t.text, juce::Justification::centred, true);
    }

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

void Editor::paintReadouts (juce::Graphics& g, juce::Rectangle<int> r, bool big)
{
    const auto t = theme();
    g.setColour (t.hair);
    g.fillRect (r.getX(), r.getBottom() - 1, r.getWidth(), 1);

    const auto a = proc.getAnalysis();

    juce::String bpmText = ar (u8"—");
    if (a.bpm > 0.0)
        bpmText = juce::String (a.bpm, 1);

    juce::String keyText = ar (u8"—");
    if (a.valid)
        keyText = juce::String (keyName (a.keyIndex, a.minor)) + (a.minor ? ar (u8" min") : ar (u8" maj"));

    juce::String dur = ar (u8"—");
    if (proc.hasAudio())
        dur = mmss (proc.loadedSeconds());

    struct Item { const char* label; juce::String value, unit, sub; };

    // no confidence figure: it reads as the plugin doubting itself
    const juce::String bpmSub = juce::String();
    const juce::String keySub = juce::String();
    const juce::String rateUnit = proc.hasAudio() ? juce::String (proc.rate() / 1000.0, 1) + " kHz" : juce::String();
    const juce::String chanSub = proc.hasAudio()
                                   ? (ar (u8"ستيريو"))
                                   : juce::String();

    const Item items[3] = {
        { u8"السرعة", bpmText, "BPM", bpmSub },
        { u8"المقام", keyText, {}, keySub },
        { u8"المدة",   dur,     rateUnit, chanSub }
    };

    const int colW = r.getWidth() / 3;

    tempoUp = tempoDown = keyRel = {};

    if (proc.hasAudio() && a.bpm > 0.0)
    {
        auto col = r.withTrimmedLeft (0).withWidth (colW).reduced (pad, 0);
        auto row = juce::Rectangle<int> (col.getX(), r.getBottom() - 34, col.getWidth(), 22);
        auto b1 = row.removeFromRight (44).withSizeKeepingCentre (40, 22);
        row.removeFromRight (6);
        auto b2 = row.removeFromRight (44).withSizeKeepingCentre (40, 22);

        tempoDown = b2;
        tempoUp = b1;

        for (auto* b : { &b1, &b2 })
        {
            juce::Path bp;
            bp.addRoundedRectangle (b->toFloat(), 5.0f);
            g.setColour (t.panel);
            g.fillPath (bp);
            g.setColour (t.hair);
            g.drawRoundedRectangle (b->toFloat().reduced (0.5f), 5.0f, 1.0f);
        }

        text (g, u8"×2", b1, 12.0f, t.text, juce::Justification::centred, true);
        text (g, u8"÷2", b2, 12.0f, t.text, juce::Justification::centred, true);
    }

    if (a.valid)
    {
        auto col = r.withTrimmedLeft (colW).withWidth (colW).reduced (pad, 0);
        auto b = juce::Rectangle<int> (col.getX(), r.getBottom() - 34, 78, 22);
        b.setX (col.getRight() - b.getWidth());
        keyRel = b;

        juce::Path bp;
        bp.addRoundedRectangle (b.toFloat(), 5.0f);
        g.setColour (proc.keyCorrected() ? t.tabOn : t.panel);
        g.fillPath (bp);
        g.setColour (proc.keyCorrected() ? t.border : t.hair);
        g.drawRoundedRectangle (b.toFloat().reduced (0.5f), 5.0f, 1.0f);
        text (g, ar (u8"نسبي"), b, 11.5f, t.text, juce::Justification::centred, true);
    }

    for (int i = 0; i < 3; ++i)
    {
        auto c = r.withTrimmedLeft (i * colW).withWidth (colW).reduced (pad, 0);
        if (i > 0)
        {
            g.setColour (t.hair);
            g.fillRect (c.getX() - pad, r.getY() + 10, 1, r.getHeight() - 20);
        }

        if (! big)
        {
            auto inner = c.withTrimmedTop (14).withTrimmedBottom (14);
            text (g, ar (items[i].label), inner.removeFromTop (19), 14.0f, t.textMute, juce::Justification::centredRight, true);

            auto valueRow = inner.removeFromTop (60);
            auto unitArea = valueRow.removeFromLeft (66);
            text (g, items[i].value, valueRow, 50.0f, t.text, juce::Justification::centredRight, true);
            if (items[i].unit.isNotEmpty())
                text (g, items[i].unit, unitArea, 13.0f, t.textDim, juce::Justification::centredLeft, true);
            if (items[i].sub.isNotEmpty())
                text (g, items[i].sub, inner.removeFromTop (18), 12.5f, t.textMute, juce::Justification::centredRight);
        }
        else
        {
            auto inner = c.withTrimmedTop (40).withTrimmedBottom (24);
            text (g, ar (items[i].label), inner.removeFromTop (24), 15.0f, t.textMute, juce::Justification::centred, true);

            auto valueRow = inner.removeFromTop (juce::jmin (120, inner.getHeight() - 40));
            text (g, items[i].value, valueRow, 80.0f, t.text, juce::Justification::centred, true);

            if (items[i].unit.isNotEmpty())
                text (g, items[i].unit, inner.removeFromTop (22), 14.0f, t.textDim, juce::Justification::centred, true);
            if (items[i].sub.isNotEmpty())
                text (g, items[i].sub, inner.removeFromTop (20), 13.0f, t.textMute, juce::Justification::centred);
        }
    }
}

void Editor::paintJobs (juce::Graphics& g, juce::Rectangle<int> r)
{
    const auto t = theme();
    auto row = r.reduced (pad, 0).withTrimmedTop (11).withHeight (34);

    text (g, ar (u8"الشغل"), row.removeFromRight (56), 11.0f, t.textMute, juce::Justification::centredRight, true);

    const int tabW = 92;
    int x = row.getRight() - 4;
    for (int i = 4; i >= 0; --i)
    {
        tabArea[i] = juce::Rectangle<int> (x - tabW, row.getY(), tabW, row.getHeight());
        x -= tabW;
    }

    auto seg = juce::Rectangle<int> (tabArea[0].getX(), row.getY(), tabW * 5 + 8, row.getHeight());
    g.setColour (t.panel);
    g.fillRoundedRectangle (seg.toFloat(), 7.0f);
    g.setColour (t.hair);
    g.drawRoundedRectangle (seg.toFloat().reduced (0.5f), 7.0f, 1.0f);

    const char* labels[5] = { u8"الاتنين", u8"ستيمات", u8"سرعة ومقام", u8"الميلودي", u8"المطابقة" };
    for (int i = 0; i < 5; ++i)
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
    row.removeFromRight (10);

    // clearing the track sits next to it, not buried somewhere else
    clearButton = {};
    if (proc.hasAudio())
    {
        clearButton = row.removeFromRight (104).withSizeKeepingCentre (104, 34);
        row.removeFromRight (8);

        juce::Path cpb;
        cpb.addRoundedRectangle (clearButton.toFloat(), 8.0f);
        g.setColour (t.panel);
        g.fillPath (cpb);
        g.setColour (t.hair);
        g.drawRoundedRectangle (clearButton.toFloat().reduced (0.5f), 8.0f, 1.0f);
        text (g, ar (u8"امسح التراك"), clearButton, 12.5f, t.text, juce::Justification::centred, true);
    }

    fileArea = row.withTrimmedRight (10);

    // drop zone: bigger than the chip it sits beside, and it answers the drag
    {
        const bool hot = dragActive && dragOverDrop;

        juce::Path p;
        p.addRoundedRectangle (dropArea.toFloat(), 9.0f);
        g.setColour (hot ? t.accent.withAlpha (0.16f) : t.panel);
        g.fillPath (p);

        juce::PathStrokeType stroke (hot ? 1.8f : 1.0f);
        juce::Path dashed;
        const float dashPattern[] = { 4.0f, 3.0f };
        stroke.createDashedStroke (dashed, p, dashPattern, 2, juce::AffineTransform(), 1.0f);
        g.setColour (hot ? t.accent : t.dropBorder);
        g.fillPath (dashed);

        if (dragActive && ! dragOverDrop)
        {
            // somewhere else in the window: say it plainly rather than doing nothing
            g.setColour (t.textMute.withAlpha (0.5f));
            g.fillRoundedRectangle (dropArea.toFloat(), 9.0f);
        }

        text (g, hot ? ar (u8"سيبه هنا") : ar (u8"اسحب البيت هنا"),
              dropArea.withTrimmedRight (38), hot ? 17.0f : 15.0f,
              hot ? t.accent : t.text, juce::Justification::centredRight, true);
        text (g, "WAV · MP3 · FLAC · AIFF", dropArea.withTrimmedRight (38).withTrimmedTop (18),
              9.5f, t.textMute, juce::Justification::centredRight);
    }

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

        auto meta = proc.loadedMeta();
        if (proc.wasTruncated())
            meta += ar (u8" · ١٠ دقايق");
        text (g, meta, fileArea.reduced (8, 0).withTrimmedTop (31).withHeight (15), 11.0f, t.textMute, juce::Justification::centredRight);
    }

    // record chip: arms the capture of whatever the host feeds the plugin
    g.setColour (t.panelAlt);
    g.fillRoundedRectangle (recArea.toFloat(), 9.0f);
    g.setColour (proc.isCapturing() ? t.accent : t.hair);
    g.drawRoundedRectangle (recArea.toFloat().reduced (0.5f), 9.0f, 1.0f);

    if (proc.isCapturing())
    {
        g.setColour (t.accent);
        g.fillRect ((float) recArea.getX() + 20.0f, (float) recArea.getCentreY() - 4.0f, 8.0f, 8.0f);
        text (g, ar (u8"قف") + " · " + mmss (proc.captureSeconds()), recArea.withTrimmedLeft (40), 14.0f, t.text, juce::Justification::centred, true);
    }
    else
    {
        g.setColour (t.accent);
        g.fillEllipse ((float) recArea.getX() + 22.0f, (float) recArea.getCentreY() - 3.5f, 7.0f, 7.0f);
        text (g, ar (u8"سجّل من البرنامج"), recArea.withTrimmedLeft (40), 14.0f, t.text, juce::Justification::centred, true);
    }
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
            text (g, ar (u8"فصل"), label, 13.0f, t.text, juce::Justification::centred, true);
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
            auto msg = ar (u8"الفصل فشل");

            if (why.containsIgnoreCase ("runtime"))
                msg = ar (u8"ملف التشغيل ناقص");
            else if (why.containsIgnoreCase ("model"))
                msg = ar (u8"الموديل ناقص");
            else if (why.isNotEmpty())
                msg = ar (u8"الفصل فشل") + " · " + why;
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
    text (g, ar (u8"حمّل بيت"), inner.removeFromTop (26), 16.0f, t.text, juce::Justification::centred, true);
    inner.removeFromTop (14);

    auto btn = inner.removeFromTop (50).withSizeKeepingCentre (210, 50);
    g.setColour (t.accent);
    g.fillRoundedRectangle (btn.toFloat(), 11.0f);
    text (g, ar (u8"اختار ملف"), btn, 16.0f, juce::Colours::white, juce::Justification::centred, true);
    pickButton = btn;

    inner.removeFromTop (14);
    text (g, ar (u8"أو اسحبه هنا"), inner.removeFromTop (20), 12.0f, t.textMute, juce::Justification::centred);
}

void Editor::paintStems (juce::Graphics& g, juce::Rectangle<int> r)
{
    const auto t = theme();
    auto area = r.reduced (pad, 0);

    auto head = area.removeFromTop (30);
    text (g, ar (u8"الستيمات"), head.removeFromRight (86), 14.0f, t.text, juce::Justification::centredRight, true);

    // the list scrolls under the header and the loaded-track row when it does
    // not fit, and shows no scrollbar when it does
    for (int i = 0; i < StemSeparator::numStems; ++i) { muteArea[i] = {}; faderArea[i] = {}; }

    listArea = area;
    const int rowH = 88;
    const int contentH = rowH * StemSeparator::numStems;

    const int maxScroll = juce::jmax (0, contentH - listArea.getHeight());
    scrollY = juce::jlimit (0, maxScroll, scrollY);

    g.saveState();
    g.reduceClipRegion (listArea);

    for (int i = 0; i < StemSeparator::numStems; ++i)
    {
        auto row = juce::Rectangle<int> (listArea.getX(), listArea.getY() + i * rowH - scrollY,
                                         listArea.getWidth(), rowH);

        if (row.getBottom() <= listArea.getY() || row.getY() >= listArea.getBottom())
            continue;

        g.setColour (t.hair);
        g.fillRect (row.getX(), row.getY(), row.getWidth(), 1);

        auto inner = row.reduced (0, 8);
        auto nameArea = inner.removeFromRight (84);
        auto handle = inner.removeFromLeft (132);

        g.setColour (t.wave[i]);
        g.fillRoundedRectangle ((float) row.getRight() - 1.0f, (float) row.getCentreY() - 14.0f, 3.0f, 28.0f, 2.0f);
        text (g, ar (StemSeparator::stemNameAr (i)), nameArea, 15.0f, t.text, juce::Justification::centredRight, true);

        // play this stem
        auto play = inner.removeFromLeft (42).withSizeKeepingCentre (34, 34);
        stemPlayArea[i] = play;

        // every stem can be saved as well as dragged, in the same place it is
        // dragged from
        auto save = inner.removeFromLeft (44).withSizeKeepingCentre (40, 26);
        saveArea[i] = save;
        g.setColour (t.panel);
        g.fillRoundedRectangle (save.toFloat(), 6.0f);
        g.setColour (t.hair);
        g.drawRoundedRectangle (save.toFloat().reduced (0.5f), 6.0f, 1.0f);
        text (g, juce::String::fromUTF8 (u8"\u2193"), save, 14.0f, t.text, juce::Justification::centred, true);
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

        // mono / stereo, one cell each, and the choice is real
        auto ms = inner.removeFromLeft (68).withSizeKeepingCentre (68, 22);
        msArea[i] = ms;
        g.setColour (t.panel);
        g.fillRoundedRectangle (ms.toFloat(), 4.0f);
        g.setColour (t.hair);
        g.drawRoundedRectangle (ms.toFloat().reduced (0.5f), 4.0f, 1.0f);

        const int fileCh = proc.stemFileChannels (i);
        const bool mono = fileCh > 0 ? (fileCh == 1) : proc.stemMono (i);
        const bool canChoose = proc.stemWidthAllowed();
        auto msL = ms.removeFromLeft (31);
        if (mono)
        {
            g.setColour (t.tabOn);
            g.fillRoundedRectangle (msL.toFloat().reduced (1.0f), 3.0f);
        }
        text (g, "MONO", msL, 9.5f, mono ? t.text : t.textMute, juce::Justification::centred, true);
        text (g, "STEREO", ms, 9.5f, (! mono && canChoose) ? t.text : t.textMute, juce::Justification::centred, true);

        inner.removeFromLeft (10);

        // mute, then the level for listening. Both are monitoring only: the WAV
        // dragged into the host is written from the untouched stem.
        auto mute = inner.removeFromLeft (30).withSizeKeepingCentre (28, 22);
        muteArea[i] = mute;
        {
            const bool muted = proc.stemMuted (i);
            g.setColour (muted ? t.accent.withAlpha (0.9f) : t.panel);
            g.fillRoundedRectangle (mute.toFloat(), 4.0f);
            g.setColour (muted ? t.accent : t.hair);
            g.drawRoundedRectangle (mute.toFloat().reduced (0.5f), 4.0f, 1.0f);
            text (g, muted ? ar (u8"صامت") : ar (u8"سمع"), mute, 9.0f,
                  muted ? juce::Colours::white : t.textDim, juce::Justification::centred, true);
        }

        inner.removeFromLeft (8);

        auto fader = inner.removeFromLeft (86).withSizeKeepingCentre (86, 10);
        faderArea[i] = fader.expanded (0, 8);
        {
            const float gain = proc.stemGain (i) / 1.5f;      // 0 .. 1 across the bar
            juce::Rectangle<int> track (fader.getX(), fader.getCentreY() - 2, fader.getWidth(), 4);
            g.setColour (t.hair);
            g.fillRoundedRectangle (track.toFloat(), 2.0f);
            g.setColour (t.wave[i]);
            g.fillRoundedRectangle (track.withWidth (juce::jmax (3, (int) ((float) track.getWidth() * gain))).toFloat(), 2.0f);

            const int knobX = track.getX() + (int) ((float) track.getWidth() * gain);
            g.setColour (t.text);
            g.fillEllipse ((float) knobX - 3.5f, (float) track.getCentreY() - 3.5f, 7.0f, 7.0f);
        }

        inner.removeFromLeft (10);

        // duration
        text (g, mmss (proc.stemSeconds (i)), inner.removeFromLeft (44), 12.0f, t.textMute, juce::Justification::centredRight);

        // the stem's own waveform
        auto wave = inner.withTrimmedLeft (12).withTrimmedRight (12);
        g.setColour (t.hair);
        g.fillRect (wave.getX(), wave.getCentreY(), wave.getWidth(), 1);

        std::vector<float> pk;
        proc.copyStemPeaks (i, pk);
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

            if (thisOne)
            {
                const double len = proc.stemSeconds (i);
                const double at = len > 0.0 ? juce::jlimit (0.0, 1.0, proc.playPosition() / len) : 0.0;
                const float x = (float) wave.getX() + (float) wave.getWidth() * (float) at;
                g.setColour (t.accent);
                g.fillRect (x, (float) wave.getY(), 2.0f, (float) wave.getHeight());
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

        // grip dots on the left, the words on the right, and the whole pill is the
        // target: it reads as something you pick up
        g.setColour (t.textDim);
        for (int gy = 0; gy < 3; ++gy)
            for (int gx = 0; gx < 2; ++gx)
                g.fillEllipse ((float) handleBox.getX() + 12.0f + (float) gx * 4.5f,
                               (float) handleBox.getCentreY() - 6.0f + (float) gy * 5.0f, 2.2f, 2.2f);

        text (g, ar (u8"اسحب للبرنامج"), handleBox.withTrimmedLeft (26).withTrimmedRight (10),
              11.5f, t.text, juce::Justification::centredRight, true);
    }

    g.restoreState();

    // the scrollbar itself, only when there is something to scroll
    scrollBar = {};
    if (maxScroll > 0)
    {
        auto track = listArea.removeFromLeft (6).reduced (0, 2);
        scrollBar = track;

        g.setColour (t.hair);
        g.fillRoundedRectangle (track.toFloat(), 3.0f);

        const float visible = (float) listArea.getHeight() / (float) contentH;
        const int thumbH = juce::jmax (28, (int) ((float) track.getHeight() * visible));
        const int travel = track.getHeight() - thumbH;
        const int thumbY = track.getY() + (maxScroll > 0 ? (int) ((float) travel * (float) scrollY / (float) maxScroll) : 0);

        g.setColour (t.textDim.withAlpha (0.7f));
        g.fillRoundedRectangle (juce::Rectangle<int> (track.getX(), thumbY, track.getWidth(), thumbH).toFloat(), 3.0f);
    }
}

void Editor::paintUpdate (juce::Graphics& g, juce::Rectangle<int> r)
{
    updateButton = {};
    const int state = proc.updateState();

    // nothing to say when he is current or a check is still running: the card
    // carries those two states, and a banner would read like a failure
    if (state == Processor::updateIdle || state == Processor::updateCurrent
        || state == Processor::updateChecking)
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

    juce::String title, line, button;
    const auto v = proc.updateVersion();

    switch (state)
    {
        case Processor::updateAvailable:
            title = ar (u8"تحديث جاهز");
            line  = ar (u8"بينزّل");
            button = ar (u8"نزّله دلوقتي");
            break;
        case Processor::updateDownloading:
            title = ar (u8"بينزّل");
            break;
        case Processor::updateDownloaded:
            title = ar (u8"التحديث اتنزّل");
            line  = ar (u8"ثبّت، وبعدها اقفل البرنامج");
            button = ar (u8"ثبّت");
            break;
        case Processor::updateInstalling:
            title = ar (u8"هيتثبت لوحده");
            line  = ar (u8"اقفل البرنامج وافتحه");
            button = ar (u8"تمام");
            break;
        default:
            title = ar (u8"التحديث اتوقف");
            line  = proc.updateNote().isNotEmpty() ? proc.updateNote()
                                                   : ar (u8"التحديث اتوقف");
            button = ar (u8"تمام");
            break;
    }

    text (g, title, head.withTrimmedRight (14), 13.0f, t.text, juce::Justification::centredRight, true);
    if (v.isNotEmpty())
        text (g, v, head, 9.5f, t.textMute, juce::Justification::centredLeft);

    inner.removeFromTop (6);

    if (state == Processor::updateDownloading)
    {
        line = juce::String ((int) (proc.updateProgress() * 100.0f)) + "%";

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

    if (line.isNotEmpty())
        text (g, line, inner.removeFromTop (16), 10.5f, t.textMute, juce::Justification::centredRight);

    if (button.isNotEmpty())
    {
        auto btnRow = inner.removeFromTop (28);
        auto btn = btnRow.removeFromRight (120).withSizeKeepingCentre (120, 28);
        const bool primary = (state == Processor::updateAvailable || state == Processor::updateDownloaded);
        g.setColour (primary ? t.accent : t.panel);
        g.fillRoundedRectangle (btn.toFloat(), 7.0f);
        g.setColour (primary ? t.accent : t.hair);
        g.drawRoundedRectangle (btn.toFloat().reduced (0.5f), 7.0f, 1.0f);
        text (g, button, btn, 11.5f, primary ? juce::Colours::white : t.text, juce::Justification::centred, true);
        updateButton = btn;
    }
}

void Editor::paintFooter (juce::Graphics& g, juce::Rectangle<int> r)
{
    const auto t = theme();
    g.setColour (t.hair);
    g.fillRect (r.getX(), r.getY(), r.getWidth(), 1);

    text (g, "v" + juce::String (Processor::version) + " · VST3", r.reduced (pad, 0), 12.5f, t.textMute, juce::Justification::centredRight);
}

// The company and the update control live behind the cherry in the header, so
// nothing is squeezed into the footer where it cannot be read.
void Editor::paintDragHint (juce::Graphics& g)
{
    if (! dragActive || dragOverDrop)
        return;

    const auto t = theme();
    g.setColour (t.win.withAlpha (0.35f));
    g.fillAll();
}

void Editor::paintInfoCard (juce::Graphics& g)
{
    const auto t = theme();
    const auto all = getLocalBounds();

    g.setColour (juce::Colours::black.withAlpha (0.45f));
    g.fillRect (all);

    auto card = juce::Rectangle<int> (0, 0, juce::jmin (all.getWidth() - 2 * pad, 420), 244);
    card.setPosition (all.getRight() - pad - card.getWidth(), barH + 8);

    juce::Path cp;
    cp.addRoundedRectangle (card.toFloat(), 12.0f);
    g.setColour (t.panelAlt);
    g.fillPath (cp);
    g.setColour (t.hair);
    g.drawRoundedRectangle (card.toFloat().reduced (0.5f), 12.0f, 1.0f);

    auto inner = card.reduced (18, 16);

    // the mark alone: the cherries from his own artwork, transparent, nothing
    // written beside them and nothing under them
    if (cherries.isValid())
    {
        const int h = 58;
        juce::Rectangle<float> m (0.0f, 0.0f, 0.0f, (float) h);
        m.setWidth (h * (float) cherries.getWidth() / (float) cherries.getHeight());
        m.setX ((float) inner.getRight() - m.getWidth());
        m.setY ((float) inner.getY());
        g.drawImage (cherries, m);
        inner.removeFromTop (h + 10);
    }

    g.setColour (t.hair);
    g.fillRect (inner.getX(), inner.getY(), inner.getWidth(), 1);
    inner.removeFromTop (12);

    {
        backButton = juce::Rectangle<int> (inner.getX(), inner.getY(), 78, 24);
        juce::Path bp;
        bp.addRoundedRectangle (backButton.toFloat(), 6.0f);
        g.setColour (t.panel);
        g.fillPath (bp);
        g.setColour (t.hair);
        g.drawRoundedRectangle (backButton.toFloat().reduced (0.5f), 6.0f, 1.0f);
        text (g, ar (u8"رجوع"), backButton, 12.0f, t.text, juce::Justification::centred, true);
    }

    text (g, ar (u8"النسخة ") + "v" + juce::String (Processor::version),
         inner.removeFromTop (20), 13.0f, t.textDim, juce::Justification::centredRight);
    text (g, ar (u8"VST3 · 64-bit"),
         inner.removeFromTop (20), 12.0f, t.textMute, juce::Justification::centredRight);

    // an older copy under Program Files would win the host's scan and keep the
    // old build on screen; say where it is instead of letting him guess
    {
        auto stale = juce::File::getSpecialLocation (juce::File::globalApplicationsDirectory)
                       .getChildFile ("Common Files").getChildFile ("VST3")
                       .getChildFile ("FRTS Audio Labs");
        if (stale.isDirectory())
        {
            text (g, ar (u8"نسخة قديمة في Program Files"),
                 inner.removeFromTop (34), 11.5f, juce::Colours::orange, juce::Justification::centredRight, true);
        }
    }

    inner.removeFromTop (8);

    // what the update check found, in plain words
    const int state = proc.updateState();
    juce::String status;
    switch (state)
    {
        case Processor::updateAvailable:   status = ar (u8"فيه تحديث ") + proc.updateVersion(); break;
        case Processor::updateDownloading: status = ar (u8"بينزّل"); break;
        case Processor::updateDownloaded:  status = ar (u8"جاهز للتثبيت"); break;
        case Processor::updateInstalling:  status = ar (u8"هيتثبت بعد الإغلاق"); break;
        case Processor::updateFailed:      status = proc.updateNote(); break;
        case Processor::updateCurrent:     status = ar (u8"انت على آخر نسخة"); break;
        default: break;
    }

    if (status.isNotEmpty())
        text (g, status, inner.removeFromTop (22), 12.0f,
              state == Processor::updateFailed ? juce::Colours::orange : t.text, juce::Justification::centredRight, true);

    // the check button sits at the foot of the card; the reset is out in the
    // header where he can reach it without opening anything
    checkButton = juce::Rectangle<int> (inner.getX(), inner.getBottom() - 40, inner.getWidth(), 38);
    {
        juce::Path bp;
        bp.addRoundedRectangle (checkButton.toFloat(), 8.0f);
        g.setColour (t.accent);
        g.fillPath (bp);
        text (g, ar (u8"تحقق"), checkButton, 14.0f, juce::Colours::white, juce::Justification::centred, true);
    }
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

void Editor::mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w)
{
    if (listArea.isEmpty())
        return;

    const int contentH = 88 * StemSeparator::numStems;
    const int maxScroll = juce::jmax (0, contentH - listArea.getHeight());
    if (maxScroll <= 0)
        return;

    const int step = juce::jmax (24, listArea.getHeight() / 3);
    const int delta = (int) (-w.deltaY * (float) step * 2.0f);

    scrollY = juce::jlimit (0, maxScroll, scrollY + delta);
    repaint();
}

void Editor::mouseDown (const juce::MouseEvent& e)
{
    const auto p = e.getPosition();

    if (infoButton.contains (p))
    {
        infoOpen = ! infoOpen;
        resetConfirm = false;
        repaint();
        return;
    }

    // the card is a panel over the window: it takes the click and nothing under
    // it is hit by accident
    if (infoOpen)
    {
        if (backButton.contains (p))
            infoOpen = false;
        else if (checkButton.contains (p))
            proc.requestUpdateCheck();
        repaint();
        return;
    }

    if (! scrollBar.isEmpty() && scrollBar.expanded (4, 0).contains (p))
    {
        scrollDrag = true;
        scrollDragStartY = p.y;
        scrollDragStartScroll = scrollY;
        return;
    }

    // reset asks once, then does it
    if (resetButton.contains (p))
    {
        if (resetConfirm)
        {
            proc.resetAll();
            resetConfirm = false;
        }
        else
        {
            resetConfirm = true;
        }

        repaint();
        return;
    }

    if (! reanalyseButton.isEmpty() && reanalyseButton.contains (p))
    {
        proc.reanalyse();
        repaint();
        return;
    }

    // anything else cancels a pending reset confirmation
    if (resetConfirm) { resetConfirm = false; repaint(); }

    if (updateButton.contains (p))
    {
        const int state = proc.updateState();
        if (state == Processor::updateAvailable)      proc.startUpdateDownload();
        else if (state == Processor::updateDownloaded) proc.startUpdateInstall();
        else                                          proc.dismissUpdate();
        repaint();
        return;
    }

    for (int i = 0; i < StemSeparator::numStems; ++i)
        if (saveArea[i].contains (p)) { saveStem (i); return; }

    if (clearButton.contains (p))
    {
        proc.clearAll();
        repaint();
        return;
    }

    for (int i = 0; i < 3; ++i)
        if (themeArea[i].contains (p)) { proc.themeChoice = i; repaint(); return; }

    for (int i = 0; i < 5; ++i)
        if (tabArea[i].contains (p))
        {
            proc.activeTab = i;
            proc.ensureWorkForTab (i);
            repaint();
            return;
        }

    if (! tempoUp.isEmpty() && tempoUp.contains (p)) { proc.nudgeTempo (true); repaint(); return; }
    if (! tempoDown.isEmpty() && tempoDown.contains (p)) { proc.nudgeTempo (false); repaint(); return; }
    if (! keyRel.isEmpty() && keyRel.contains (p)) { proc.toggleRelativeKey(); repaint(); return; }

    if (pickButton.contains (p)) { openChooser(); return; }
    if (recArea.contains (p)) { toggleRecord(); return; }
    if (playArea.contains (p)) { proc.togglePlay(); repaint(); return; }
    if (fileArea.contains (p)) { openChooser(); return; }
    if (dropArea.contains (p)) { openChooser(); return; }

    for (int i = 0; i < StemSeparator::numStems; ++i)
    {
        if (stemPlayArea[i].contains (p)) { proc.togglePlay (i); repaint(); return; }

        if (! faderArea[i].isEmpty() && faderArea[i].contains (p))
        {
            dragFader = i;
            const float x = (float) juce::jlimit (0, faderArea[i].getWidth(), p.x - faderArea[i].getX());
            proc.setStemGain (i, 1.5f * x / (float) juce::jmax (1, faderArea[i].getWidth()));
            repaint();
            return;
        }

        if (! muteArea[i].isEmpty() && muteArea[i].contains (p))
        {
            proc.setStemMuted (i, ! proc.stemMuted (i));
            repaint();
            return;
        }

        if (msArea[i].contains (p))
        {
            const bool mono = p.x < msArea[i].getCentreX();
            proc.setStemMono (i, mono);
            repaint();
            return;
        }
    }

    if (proc.hasStems())
    {
        for (int i = 0; i < StemSeparator::numStems; ++i)
            if (handleArea[i].contains (p)) { dragStem = i; return; }
    }
}

void Editor::saveStem (int stem)
{
    if (! proc.hasStems() || stem < 0 || stem >= StemSeparator::numStems)
        return;

    const auto suggested = juce::File::getSpecialLocation (juce::File::userMusicDirectory)
                               .getChildFile (proc.stemWavFile (stem).getFileName());

    stemSaver = std::make_unique<juce::FileChooser> (ar (u8"حفظ الستيم"), suggested, "*.wav");

    stemSaver->launchAsync (juce::FileBrowserComponent::saveMode
                            | juce::FileBrowserComponent::canSelectFiles
                            | juce::FileBrowserComponent::warnAboutOverwriting,
                            [this, stem] (const juce::FileChooser& fc)
                            {
                                auto f = fc.getResult();
                                if (f == juce::File())
                                    return;

                                if (! f.hasFileExtension ("wav"))
                                    f = f.withFileExtension ("wav");

                                proc.saveStemTo (stem, f);
                            });
}

void Editor::startDragOut (int stem)
{
    if (! proc.hasStems() || stem < 0 || stem >= StemSeparator::numStems)
        return;

    const auto f = proc.stemWavFile (stem);

    if (f.existsAsFile())
        juce::DragAndDropContainer::performExternalDragDropOfFiles (
            juce::StringArray (f.getFullPathName()), false, this);
}

void Editor::mouseDrag (const juce::MouseEvent& e)
{
    if (dragFader >= 0 && dragFader < StemSeparator::numStems && ! faderArea[dragFader].isEmpty())
    {
        const auto p = e.getPosition();
        const float x = (float) juce::jlimit (0, faderArea[dragFader].getWidth(), p.x - faderArea[dragFader].getX());
        proc.setStemGain (dragFader, 1.5f * x / (float) juce::jmax (1, faderArea[dragFader].getWidth()));
        repaint();
        return;
    }

    if (scrollDrag)
    {
        const int contentH = 88 * StemSeparator::numStems;
        const int maxScroll = juce::jmax (0, contentH - listArea.getHeight());
        if (maxScroll > 0 && scrollBar.getHeight() > 0)
        {
            const float travel = (float) juce::jmax (1, scrollBar.getHeight() - 28);
            const float moved = (float) (e.getPosition().y - scrollDragStartY);
            scrollY = juce::jlimit (0, maxScroll, scrollDragStartScroll + (int) (moved / travel * (float) maxScroll));
            repaint();
        }
        return;
    }

    if (dragStem < 0)
        return;

    if (e.getDistanceFromDragStart() > 6)
    {
        const int stem = dragStem;
        dragStem = -1;

        // dropped on the melody tab it stays inside the plugin and becomes the
        // melody; anywhere else it is a file for the host
        if (tabArea[3].contains (e.getPosition()))
        {
            if (proc.loadMelodyFromStem (stem))
                proc.activeTab = 3;
            repaint();
            return;
        }

        startDragOut (stem);
    }
}

void Editor::mouseUp (const juce::MouseEvent&)
{
    dragFader = -1;
    dragStem = -1;
    scrollDrag = false;
}

void Editor::openChooser()
{
    chooser.launchAsync (juce::FileBrowserComponent::openMode
                             | juce::FileBrowserComponent::canSelectFiles,
                         [this] (const juce::FileChooser& fc)
                         {
                             const auto f = fc.getResult();
                             if (f.existsAsFile())
                                 loadAndSeparate (f);
                         });
}

void Editor::loadAndSeparate (const juce::File& f)
{
    if (! proc.hasAudio())
    {
        proc.loadFile (f);
        proc.ensureWorkForTab (proc.activeTab.load());
        repaint();
        return;
    }

    // something is already loaded, and taking the new file throws it and its
    // stems away: he gets to say yes or no, once
    auto opts = juce::MessageBoxOptions()
                  .withIconType (juce::MessageBoxIconType::QuestionIcon)
                  .withTitle (ar (u8"فيه تراك محمّل"))
                  .withMessage (ar (u8"استبدال التراك؟"))
                  .withButton (ar (u8"امسح وحمّل"))
                  .withButton (ar (u8"سيبه"));

    juce::Component::SafePointer<Editor> safe (this);
    juce::AlertWindow::showAsync (opts, [safe, f] (int result)
    {
        if (safe == nullptr || result != 1)
            return;

        safe->proc.clearAll();
        safe->proc.loadFile (f);
        safe->proc.ensureWorkForTab (safe->proc.activeTab.load());
        safe->repaint();
    });
}

void Editor::toggleRecord()
{
    if (proc.isCapturing())
    {
        proc.stopCapture();
        proc.startSeparation();
    }
    else
    {
        if (proc.hasAudio())
        {
            auto opts = juce::MessageBoxOptions()
                          .withIconType (juce::MessageBoxIconType::QuestionIcon)
                          .withTitle (ar (u8"استبدال التراك؟"))
                          .withMessage (ar (u8"استبدال التراك؟"))
                          .withButton (ar (u8"امسح وحمّل"))
                          .withButton (ar (u8"سيبه"));

            juce::Component::SafePointer<Editor> safe (this);
            juce::AlertWindow::showAsync (opts, [safe] (int result)
            {
                if (safe == nullptr || result != 1)
                    return;

                safe->proc.clearAll();
                safe->proc.startCapture();
                safe->repaint();
            });
        }
        else
        {
            proc.startCapture();
        }
    }
    repaint();
}

void Editor::fileDragEnter (const juce::StringArray& files, int, int)
{
    dragActive = ! files.isEmpty();
    dragOverDrop = false;
    repaint();
}

void Editor::fileDragExit (const juce::StringArray&)
{
    dragActive = false;
    dragOverDrop = false;
    repaint();
}

void Editor::fileDragMove (const juce::StringArray&, int x, int y)
{
    const bool over = dropArea.contains (x, y);
    if (over != dragOverDrop) { dragOverDrop = over; repaint(); }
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
    loadAndSeparate (juce::File (files[0]));
}

void Editor::timerCallback()
{
    if (proc.isCapturing() && proc.captureIsFull())
    {
        proc.stopCapture();
        proc.startSeparation();
        repaint();
        return;
    }

    // keep drawing while something is moving, and draw once more when it stops,
    // so a finished analysis or separation lands on screen without a click
    const bool analysing = proc.isAnalysing();
    const int stems = proc.stemsState();
    const int up = proc.updateState();

    const bool busy = analysing || proc.isPlaying() || proc.isCapturing()
                      || stems == Processor::separatingStems
                      || up == Processor::updateDownloading;

    const bool changed = analysing != wasAnalysing || stems != wasStemState || up != wasUpdateState;
    wasAnalysing = analysing;
    wasStemState = stems;
    wasUpdateState = up;

    if (busy || changed)
        repaint();
}
}
