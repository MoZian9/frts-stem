#include "MatchPanel.h"

namespace frts
{
namespace
{
    constexpr int pad = 14;
    constexpr int rowGap = 10;
    constexpr int cardH = 132;
    constexpr int dirH = 46;
    constexpr int readH = 62;

    juce::String ar (const char* utf8) { return juce::String::fromUTF8 (utf8); }
    juce::String signedNumber (int v) { return (v > 0 ? "+" : "") + juce::String (v) + " st"; }
}

MatchPanel::MatchPanel (Processor& p) : proc (p)
{
    startTimerHz (12);
}

Theme MatchPanel::theme() const
{
    const int choice = proc.themeChoice.load();
    if (choice == 2) return Theme::light();
    if (choice == 1) return Theme::dark();
    return juce::Desktop::getInstance().isDarkModeActive() ? Theme::light() : Theme::dark();
}

void MatchPanel::text (juce::Graphics& g, const juce::String& s, juce::Rectangle<int> r,
                       float h, juce::Colour c, juce::Justification j, bool bold)
{
    g.setColour (c);
    g.setFont (juce::Font (h, bold ? juce::Font::bold : juce::Font::plain));
    g.drawFittedText (s, r, j, 1);
}

void MatchPanel::resized()
{
    auto a = getLocalBounds().reduced (pad);

    auto cards = a.removeFromTop (cardH);
    const int half = (cards.getWidth() - rowGap) / 2;
    card[Processor::matchVocal] = cards.removeFromLeft (half);
    cards.removeFromLeft (rowGap);
    card[Processor::matchMelody] = cards.removeFromLeft (half);

    for (int s = 0; s < 2; ++s)
    {
        auto c = card[s];
        auto bottom = c.removeFromBottom (30).reduced (10, 0);
        save[s] = bottom.removeFromRight (34);
        bottom.removeFromRight (6);
        dragOut[s] = bottom.removeFromRight (64);

        // the stems this session produced, so the singer can be picked here
        auto chipRow = c.removeFromBottom (26).reduced (10, 0);
        stemNote[s] = {};
        for (int i = 0; i < StemSeparator::numStems; ++i)
            stemChip[s][i] = {};

        if (proc.hasStems())
        {
            const int w = juce::jmax (52, chipRow.getWidth() / StemSeparator::numStems);
            for (int i = 0; i < StemSeparator::numStems; ++i)
                stemChip[s][i] = chipRow.removeFromLeft (w).reduced (2, 0);
        }
        else
        {
            stemNote[s] = chipRow;
        }

        pick[s] = c.removeFromRight (94).reduced (0, 10);
    }

    a.removeFromTop (rowGap);

    auto dirRow = a.removeFromTop (dirH);
    dirA = dirRow.removeFromLeft (170);
    dirRow.removeFromLeft (8);
    dirB = dirRow.removeFromLeft (170);
    dirRow.removeFromLeft (16);
    minus = dirRow.removeFromLeft (40);
    dirRow.removeFromLeft (6);
    plus  = dirRow.removeFromLeft (40);

    a.removeFromTop (rowGap);

    auto readRow = a.removeFromTop (readH);
    fitBar = readRow.removeFromRight (320).reduced (0, 10);
    fitBadge = fitBar.removeFromRight (72);
    fitBar.removeFromRight (10);

    a.removeFromTop (rowGap);

    auto waves = a;
    const int wh = (waves.getHeight() - rowGap) / 2;
    wave[Processor::matchVocal] = waves.removeFromTop (wh);
    waves.removeFromTop (rowGap);
    wave[Processor::matchMelody] = waves.removeFromTop (juce::jmax (0, juce::jmin (wh, waves.getHeight())));
}

void MatchPanel::paint (juce::Graphics& g)
{
    const auto t = theme();
    const char* names[2] = { u8"الفوكال", u8"الميلودي" };
    const int moving = proc.matchDirection();

    for (int s = 0; s < 2; ++s)
    {
        const bool on = moving == s;
        auto c = card[s];

        g.setColour (dropTarget == s ? t.accent.withAlpha (0.16f) : t.panel);
        g.fillRoundedRectangle (c.toFloat(), 8.0f);
        g.setColour (dropTarget == s ? t.accent : (on ? t.border : t.hair));
        g.drawRoundedRectangle (c.toFloat().reduced (0.5f), 8.0f, on ? 1.5f : 1.0f);

        auto inner = c.reduced (14, 10);
        inner.removeFromBottom (30);

        text (g, ar (names[s]), inner.removeFromTop (18), 12.0f, on ? t.accent : t.textMute,
              juce::Justification::centredLeft, true);

        if (proc.hasMatch (s))
        {
            text (g, proc.matchName (s), inner.removeFromTop (24), 15.0f, t.text,
                  juce::Justification::centredLeft, true);
            text (g, juce::String (proc.matchSeconds (s), 1) + " s", inner.removeFromTop (18), 11.0f, t.textMute,
                  juce::Justification::centredLeft);
        }
        else
        {
            text (g, ar (u8"اسحب هنا"), inner.removeFromTop (44), 15.0f, t.textDim,
                  juce::Justification::centredLeft);
        }

        auto pickArea = pick[s];
        g.setColour (t.panelAlt);
        g.fillRoundedRectangle (pickArea.toFloat(), 6.0f);
        g.setColour (t.hair);
        g.drawRoundedRectangle (pickArea.toFloat().reduced (0.5f), 6.0f, 1.0f);
        text (g, ar (u8"اختار ملف"), pickArea, 13.0f, t.text, juce::Justification::centred, true);

        // the stem row, or the reason there is not one
        if (proc.hasStems())
        {
            for (int i = 0; i < StemSeparator::numStems; ++i)
            {
                auto chip = stemChip[s][i];
                if (chip.isEmpty())
                    continue;

                const bool hot = hover == 40 + s * 4 + i;
                g.setColour (hot ? t.panelAlt : t.panel);
                g.fillRoundedRectangle (chip.toFloat(), 5.0f);
                g.setColour (t.hair);
                g.drawRoundedRectangle (chip.toFloat().reduced (0.5f), 5.0f, 1.0f);
                text (g, ar (StemSeparator::stemNameAr (i)), chip, 11.5f, t.text, juce::Justification::centred, true);
            }
        }
        else if (! stemNote[s].isEmpty())
        {
            text (g, ar (u8"\u0645\u0641\u064a\u0634 \u062a\u0631\u0627\u0643 \u0645\u062a\u0642\u0633\u0645 \u0644\u0633\u0647"),
                  stemNote[s], 11.5f, t.textDim, juce::Justification::centredLeft);
        }

        // the same pair in the same corner as every other output: save arrow, then drag
        auto chip = [&] (juce::Rectangle<int> r, const juce::String& label, bool hot)
        {
            g.setColour (hot ? t.panelAlt : t.panel);
            g.fillRoundedRectangle (r.toFloat(), 6.0f);
            g.setColour (t.hair);
            g.drawRoundedRectangle (r.toFloat().reduced (0.5f), 6.0f, 1.0f);
            text (g, label, r, 13.0f, proc.hasMatch (s) ? t.text : t.textDim, juce::Justification::centred, true);
        };

        chip (save[s], juce::String::fromUTF8 (u8"\u2193"), hover == 10 + s * 2);
        chip (dragOut[s], ar (u8"اسحب"), hover == 11 + s * 2);
    }

    // ---- which side moves ----
    const auto button = [&] (juce::Rectangle<int> r, const juce::String& label, bool on, bool hot)
    {
        g.setColour (on ? t.accent : (hot ? t.panelAlt : t.panel));
        g.fillRoundedRectangle (r.toFloat(), 6.0f);
        g.setColour (on ? t.accent : t.hair);
        g.drawRoundedRectangle (r.toFloat().reduced (0.5f), 6.0f, 1.0f);
        text (g, label, r, 14.0f, on ? juce::Colours::white : t.text, juce::Justification::centred, true);
    };

    button (dirA, ar (u8"الفوكال يتحرك"), moving == Processor::matchVocal, hover == 1);
    button (dirB, ar (u8"الميلودي يتحرك"), moving == Processor::matchMelody, hover == 2);
    button (minus, "-", false, hover == 3);
    button (plus, "+", false, hover == 4);

    // ---- the two intervals and the number ----
    const bool both = proc.hasMatch (0) && proc.hasMatch (1);
    const int needs = proc.matchNeeded();
    const int applied = proc.matchSemitones (moving);

    auto read = getLocalBounds().reduced (pad);
    read.removeFromTop (cardH + rowGap + dirH + rowGap);
    read = read.removeFromTop (readH);

    auto cell = [&] (juce::Rectangle<int> r, const juce::String& label, const juce::String& value,
                     juce::Colour valueColour)
    {
        g.setColour (t.panel);
        g.fillRoundedRectangle (r.toFloat(), 8.0f);
        g.setColour (t.hair);
        g.drawRoundedRectangle (r.toFloat().reduced (0.5f), 8.0f, 1.0f);
        text (g, label, r.removeFromTop (22).withTrimmedTop (4), 11.0f, t.textMute, juce::Justification::centred, true);
        text (g, value, r, 19.0f, valueColour, juce::Justification::centred, true);
    };

    const int cw = (read.getWidth() - 240 - rowGap * 2) / 2;
    auto needsCell = read.removeFromLeft (cw);
    read.removeFromLeft (rowGap);
    auto appliedCell = read.removeFromLeft (cw);
    read.removeFromLeft (rowGap);

    cell (needsCell, ar (u8"محتاج"), both ? signedNumber (needs) : "-", both ? t.text : t.textDim);
    cell (appliedCell, ar (u8"المطبق"), signedNumber (applied),
          applied == needs && both ? t.accent : t.text);

    auto bar = fitBar;
    g.setColour (t.panel);
    g.fillRoundedRectangle (bar.toFloat(), 8.0f);
    g.setColour (t.hair);
    g.drawRoundedRectangle (bar.toFloat().reduced (0.5f), 8.0f, 1.0f);

    auto track = bar.reduced (12, 0).withSizeKeepingCentre (bar.getWidth() - 24, 10);
    g.setColour (t.panelAlt);
    g.fillRoundedRectangle (track.toFloat(), 5.0f);

    const double fit = both ? proc.matchFit() : 0.0;

    // No colour bands. The number was tested against pairs whose answer was known
    // before it was measured, and it could not tell a pair that fits from two modes
    // on one tonic: the clash scored above every genuine fit. A green bar there
    // would be a lie, so the bar carries the number and nothing else.
    const juce::Colour band = t.textMute;

    if (both && fit > 0.0)
    {
        g.setColour (band);
        g.fillRoundedRectangle (track.toFloat().withWidth ((float) track.getWidth() * (float) (fit / 100.0)), 5.0f);
    }

    text (g, both ? juce::String (fit, 0) : juce::String ("-"), bar.reduced (12, 0).removeFromTop (24),
          13.0f, t.textMute, juce::Justification::centred);

    // ---- the two waveforms ----
    for (int s = 0; s < 2; ++s)
    {
        auto w = wave[s];
        if (w.isEmpty())
            continue;

        g.setColour (t.panel);
        g.fillRoundedRectangle (w.toFloat(), 8.0f);
        g.setColour (t.hair);
        g.drawRoundedRectangle (w.toFloat().reduced (0.5f), 8.0f, 1.0f);

        const auto& pk = proc.matchPeaks (s);
        if (pk.empty())
            continue;

        auto inner = w.reduced (10, 10);
        const int mid = inner.getCentreY();
        const int bw = juce::jmax (1, inner.getWidth() / (int) pk.size() - 1);

        for (size_t i = 0; i < pk.size(); ++i)
        {
            const int x = inner.getX() + (int) ((juce::int64) i * inner.getWidth() / (juce::int64) pk.size());
            const int h = juce::jmax (1, (int) (pk[i] * inner.getHeight() * 0.5f));
            g.setColour (t.wave[s]);
            g.fillRect (x, mid - h, bw, h * 2);
        }
    }
}

void MatchPanel::mouseMove (const juce::MouseEvent& e)
{
    const auto p = e.getPosition();
    int h = -1;

    if (dirA.contains (p)) h = 1;
    else if (dirB.contains (p)) h = 2;
    else if (minus.contains (p)) h = 3;
    else if (plus.contains (p)) h = 4;

    for (int s = 0; s < 2; ++s)
    {
        if (save[s].contains (p)) h = 10 + s * 2;
        else if (dragOut[s].contains (p) && h < 10) h = 11 + s * 2;

        for (int i = 0; i < StemSeparator::numStems; ++i)
            if (! stemChip[s][i].isEmpty() && stemChip[s][i].contains (p)) h = 40 + s * 4 + i;
    }

    if (h != hover)
    {
        hover = h;
        repaint();
    }
}

void MatchPanel::mouseExit (const juce::MouseEvent&)
{
    hover = -1;
    repaint();
}

void MatchPanel::mouseDown (const juce::MouseEvent& e)
{
    const auto p = e.getPosition();

    for (int s = 0; s < 2; ++s)
    {
        for (int i = 0; i < StemSeparator::numStems; ++i)
            if (! stemChip[s][i].isEmpty() && stemChip[s][i].contains (p))
            {
                const auto f = proc.stemWavFile (i);
                if (f.existsAsFile())
                    proc.loadMatchFile (s, f);
                repaint();
                return;
            }

        if (pick[s].contains (p)) { openChooser (s); return; }
        if (save[s].contains (p)) { saveToDisk (s); return; }
        if (dragOut[s].contains (p)) { startDragOut (s); return; }
    }

    if (dirA.contains (p)) { proc.setMatchDirection (Processor::matchVocal); repaint(); return; }
    if (dirB.contains (p)) { proc.setMatchDirection (Processor::matchMelody); repaint(); return; }
    if (minus.contains (p)) { nudge (-1); return; }
    if (plus.contains (p)) { nudge (1); return; }
}

void MatchPanel::nudge (int delta)
{
    const int moving = proc.matchDirection();
    proc.setMatchSemitones (moving, proc.matchSemitones (moving) + delta);
    repaint();
}

void MatchPanel::takeNeeded()
{
    const int moving = proc.matchDirection();
    proc.setMatchSemitones (moving, proc.matchNeeded());
    repaint();
}

void MatchPanel::openChooser (int side)
{
    chooser.launchAsync (juce::FileBrowserComponent::openMode
                         | juce::FileBrowserComponent::canSelectFiles,
                         [this, side] (const juce::FileChooser& fc)
                         {
                             const auto f = fc.getResult();
                             if (f.existsAsFile())
                             {
                                 proc.loadMatchFile (side, f);
                                 repaint();
                             }
                         });
}

void MatchPanel::startDragOut (int side)
{
    if (! proc.hasMatch (side))
        return;

    const auto f = proc.matchWavFile (side);
    if (f.existsAsFile())
        juce::DragAndDropContainer::performExternalDragDropOfFiles ({ f.getFullPathName() }, true, this);
}

void MatchPanel::saveToDisk (int side)
{
    if (! proc.hasMatch (side))
        return;

    const auto suggested = juce::File::getSpecialLocation (juce::File::userMusicDirectory)
                               .getChildFile (proc.matchFileName (side));

    saver = std::make_unique<juce::FileChooser> (ar (u8"\u062d\u0641\u0638"),
                                                 suggested, "*.wav");

    saver->launchAsync (juce::FileBrowserComponent::saveMode
                        | juce::FileBrowserComponent::canSelectFiles
                        | juce::FileBrowserComponent::warnAboutOverwriting,
                        [this, side] (const juce::FileChooser& fc)
                        {
                            auto f = fc.getResult();
                            if (f == juce::File())
                                return;

                            if (! f.hasFileExtension ("wav"))
                                f = f.withFileExtension ("wav");

                            proc.saveMatchTo (side, f);
                        });
}

bool MatchPanel::isInterestedInFileDrag (const juce::StringArray& files)
{
    if (files.isEmpty())
        return false;

    const auto ext = juce::File (files[0]).getFileExtension().toLowerCase();
    return ext == ".wav" || ext == ".mp3" || ext == ".flac" || ext == ".aiff" || ext == ".aif";
}

void MatchPanel::filesDropped (const juce::StringArray& files, int x, int)
{
    dragOver = false;

    const int side = card[1].getX() <= x ? Processor::matchMelody : Processor::matchVocal;
    dropTarget = -1;

    if (files.isEmpty())
        return;

    const juce::File f (files[0]);
    if (f.existsAsFile())
        proc.loadMatchFile (side, f);

    repaint();
}

void MatchPanel::fileDragEnter (const juce::StringArray&, int x, int)
{
    dragOver = true;
    dropTarget = card[1].getX() <= x ? Processor::matchMelody : Processor::matchVocal;
    repaint();
}

void MatchPanel::fileDragExit (const juce::StringArray&)
{
    dragOver = false;
    dropTarget = -1;
    repaint();
}

bool MatchPanel::isInterestedInDragSource (const SourceDetails& d)
{
    return d.description.toString().startsWith ("stem:");
}

void MatchPanel::itemDropped (const SourceDetails& d)
{
    const int stem = d.description.toString().fromFirstOccurrenceOf (":", false, false).getIntValue();
    const int side = d.localPosition.x >= card[1].getX() ? Processor::matchMelody : Processor::matchVocal;

    const auto f = proc.stemWavFile (stem);
    if (f.existsAsFile())
        proc.loadMatchFile (side, f);

    repaint();
}

void MatchPanel::timerCallback()
{
    repaint();
}
}
