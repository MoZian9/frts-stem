#include "MatchPanel.h"

namespace frts
{
namespace
{
    constexpr int pad = 14;
    constexpr int topPad = 6;
    constexpr int rowGap = 10;
    constexpr int cardH = 132;
    constexpr int dirH = 46;
    constexpr int readH = 62;
    constexpr int rangeH = 52;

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
    // the same rule the editor uses, or the window is light and its panels are
    // dark, which is what the first snapshot from the build showed
    return juce::Desktop::getInstance().isDarkModeActive() ? Theme::dark() : Theme::light();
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
    auto a = getLocalBounds();
    a.removeFromTop (topPad);
    a = a.reduced (pad, 0).withTrimmedBottom (pad);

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


    a.removeFromTop (rowGap);

    auto readRow = a.removeFromTop (readH);
    fitBar = fitBadge = {};

    // the steppers live inside the box they change, so the control and its value
    // are one object
    const int cw = (readRow.getWidth() - rowGap) / 2;
    auto appliedBox = readRow.removeFromRight (cw);
    appliedCellArea = appliedBox;                 // the box takes the whole width

    auto steppers = appliedBox.reduced (8, 8).removeFromRight (68);
    plus = steppers.removeFromRight (32);         // and the steppers live inside it
    steppers.removeFromRight (4);
    minus = steppers.removeFromRight (32);
    appliedValueArea = appliedBox.withTrimmedRight (76);

    needsCellArea = readRow.removeFromLeft (readRow.getWidth() - rowGap);

    a.removeFromTop (rowGap);

    rangeStrip = a.removeFromTop (rangeH);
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
    const char* names[2] = { u8"Vocal", u8"Melody" };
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
            text (g, ar (u8"Drop here"), inner.removeFromTop (44), 15.0f, t.textDim,
                  juce::Justification::centredLeft);
        }

        auto pickArea = pick[s];
        g.setColour (t.panelAlt);
        g.fillRoundedRectangle (pickArea.toFloat(), 6.0f);
        g.setColour (t.hair);
        g.drawRoundedRectangle (pickArea.toFloat().reduced (0.5f), 6.0f, 1.0f);
        text (g, ar (u8"Choose file"), pickArea, 13.0f, t.text, juce::Justification::centred, true);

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
            text (g, ar (u8"No track split yet"),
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
        chip (dragOut[s], ar (u8"Drag"), hover == 11 + s * 2);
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

    button (dirA, ar (u8"Move vocal"), moving == Processor::matchVocal, hover == 1);
    button (dirB, ar (u8"Move melody"), moving == Processor::matchMelody, hover == 2);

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

    cell (needsCellArea, ar (u8"Needs"), both ? signedNumber (needs) : "-", both ? t.text : t.textDim);
    // the label over the whole box, the value clear of the steppers inside it
    cell (appliedCellArea, ar (u8"Applied"), juce::String(), t.text);
    text (g, signedNumber (applied), appliedValueArea.withTrimmedTop (22), 19.0f,
          applied == needs && both ? t.accent : t.text, juce::Justification::centred, true);

    button (minus, "-", false, hover == 3);
    button (plus, "+", false, hover == 4);

    // ---- where the melody sits against the singer ----
    paintRange (g, rangeStrip);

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

void MatchPanel::paintRange (juce::Graphics& g, juce::Rectangle<int> r)
{
    if (r.isEmpty())
        return;

    const auto t = theme();

    g.setColour (t.panel);
    g.fillRoundedRectangle (r.toFloat(), 8.0f);
    g.setColour (t.hair);
    g.drawRoundedRectangle (r.toFloat().reduced (0.5f), 8.0f, 1.0f);

    const auto singer = proc.singerRange();
    const auto mel = proc.melodyRange();

    if (! singer.valid || ! mel.valid)
    {
        text (g, ar (u8"No range yet"), r.reduced (14, 0), 12.5f, t.textDim,
              juce::Justification::centredLeft);
        return;
    }

    // the melody as it will sound: its ends and its weight, moved by the interval
    // applied to whichever side is the one moving
    const int moving = proc.matchDirection();
    const int shift = moving == Processor::matchMelody ? proc.matchSemitones (Processor::matchMelody) : 0;

    const float melLow = mel.lowMidi + (float) shift;
    const float melHigh = mel.highMidi + (float) shift;
    const float weightLow = mel.tessituraLow + (float) shift;
    const float weightHigh = mel.tessituraHigh + (float) shift;

    float lo = juce::jmin (singer.lowMidi, melLow) - 1.0f;
    float hi = juce::jmax (singer.highMidi, melHigh) + 1.0f;

    auto bar = r.reduced (14, 0).withSizeKeepingCentre (r.getWidth() - 28, 12);
    const auto xFor = [&] (float midi) { return bar.getX() + (int) ((midi - lo) / (hi - lo) * (float) bar.getWidth()); };

    auto span = juce::Rectangle<int> (xFor (singer.lowMidi), bar.getY(),
                                      xFor (singer.highMidi) - xFor (singer.lowMidi), bar.getHeight());
    g.setColour (t.hair.withAlpha (0.9f));
    g.fillRoundedRectangle (span.toFloat(), 6.0f);
    g.setColour (t.textMute.withAlpha (0.5f));
    g.drawRoundedRectangle (span.toFloat().reduced (0.5f), 6.0f, 1.0f);

    auto ends = juce::Rectangle<int> (xFor (melLow), bar.getY() + 2,
                                      juce::jmax (2, xFor (melHigh) - xFor (melLow)), bar.getHeight() - 4);
    g.setColour (t.wave[0].withAlpha (0.55f));
    g.fillRoundedRectangle (ends.toFloat(), 4.0f);

    auto weight = juce::Rectangle<int> (xFor (weightLow), bar.getY() + 1,
                                        juce::jmax (3, xFor (weightHigh) - xFor (weightLow)), bar.getHeight() - 2);
    g.setColour (t.accent);
    g.fillRoundedRectangle (weight.toFloat(), 5.0f);

    // the same two names the melody strip carries, at the ends of the melody as
    // it will sound after the interval applied to it
    const auto nameOf = [] (float midi)
    {
        static const char* n[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
        const int m = (int) std::lround (midi);
        return juce::String (n[((m % 12) + 12) % 12]) + juce::String (m / 12 - 1);
    };

    text (g, nameOf (melLow), r.reduced (14, 0).removeFromBottom (16).removeFromLeft (60), 11.0f, t.textMute,
          juce::Justification::bottomLeft);
    text (g, nameOf (melHigh), r.reduced (14, 0).removeFromBottom (16).removeFromRight (60), 11.0f, t.textMute,
          juce::Justification::bottomRight);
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

    saver = std::make_unique<juce::FileChooser> (ar (u8"Save"),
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
