#include "MelodyPanel.h"
#include "dsp/TempoKey.h"

namespace frts
{
namespace
{
    constexpr int pad = 14;
    constexpr int topPad = 6;
    constexpr int rowGap = 10;
    constexpr int dropH = 66;
    constexpr int stemRowH = 34;
    constexpr int rangeH = 48;
    constexpr int statusH = 18;
    constexpr int keyH = 48;
    constexpr int cellsH = 30;
    constexpr int tempoH = 48;

    juce::String ar (const char* utf8) { return juce::String::fromUTF8 (utf8); }
    juce::String arrow() { return juce::String::fromUTF8 (u8"\u2192"); }
    juce::String signedNumber (int v) { return (v > 0 ? "+" : "") + juce::String (v); }
}

MelodyPanel::MelodyPanel (Processor& p) : proc (p)
{
    semisLabel.setEditable (false, true, false);
    semisLabel.setJustificationType (juce::Justification::centred);
    semisLabel.setFont (juce::Font (22.0f, juce::Font::bold));
    semisLabel.onTextChange = [this]
    {
        const int v = semisLabel.getText().getIntValue();
        proc.setMelodySemitones (v);

        const auto key = keyText();
        setStatus ("Typed " + juce::String (v) + (std::abs (v) == 1 ? " semitone" : " semitones")
                   + (key.isNotEmpty() ? " " + arrow() + " " + key : juce::String()));
    };
    addAndMakeVisible (semisLabel);

    bpmLabel.setEditable (false, true, false);
    bpmLabel.setJustificationType (juce::Justification::centred);
    bpmLabel.setFont (juce::Font (22.0f, juce::Font::bold));
    bpmLabel.onTextChange = [this]
    {
        const double v = bpmLabel.getText().getDoubleValue();
        if (v > 1.0)
            proc.setMelodyBpm (v);
        repaint();
    };
    addAndMakeVisible (bpmLabel);

    startTimerHz (12);
}

Theme MelodyPanel::theme() const
{
    const int choice = proc.themeChoice.load();
    if (choice == 2) return Theme::light();
    if (choice == 1) return Theme::dark();
    // the same rule the editor uses, or the window is light and its panels are
    // dark, which is what the first snapshot from the build showed
    return juce::Desktop::getInstance().isDarkModeActive() ? Theme::dark() : Theme::light();
}

void MelodyPanel::text (juce::Graphics& g, const juce::String& s, juce::Rectangle<int> r,
                        float h, juce::Colour c, juce::Justification j, bool bold)
{
    g.setColour (c);
    g.setFont (juce::Font (h, bold ? juce::Font::bold : juce::Font::plain));
    g.drawFittedText (s, r, j, 1);
}

void MelodyPanel::resized()
{
    auto a = getLocalBounds();
    a.removeFromTop (topPad);
    a = a.reduced (pad, 0).withTrimmedBottom (pad);

    dropArea = a.removeFromTop (dropH);
    a.removeFromTop (rowGap);

    // the stems this session produced, so a separated beat can be worked on here
    // without going back for it
    auto stemRow = a.removeFromTop (stemRowH);
    stemNote = {};
    for (int i = 0; i < StemSeparator::numStems; ++i)
        stemChip[i] = {};

    if (proc.hasStems())
    {
        const int w = 96;
        for (int i = 0; i < StemSeparator::numStems; ++i)
            stemChip[i] = stemRow.removeFromLeft (w).reduced (0, 3);
    }
    else
    {
        stemNote = stemRow;
    }

    a.removeFromTop (rowGap);

    rangeStrip = a.removeFromTop (rangeH);

    a.removeFromTop (rowGap);

    auto keyRow = a.removeFromTop (keyH);
    // the interval control sits in the middle, the two key names either side
    const int nameW = 96;
    const auto fromArea = keyRow.removeFromLeft (nameW);
    const auto toArea = keyRow.removeFromRight (nameW);
    juce::ignoreUnused (fromArea, toArea);

    auto mid = keyRow.reduced (nameW, 0);
    const int btnW = 36, fieldW = 78;

    // Three steps and a field: one semitone, one whole tone, one octave, and the
    // field takes any number he types. Each group carries its own word underneath,
    // so no press is a guess and no word has to fit between two buttons.
    auto semisGroup = mid.removeFromLeft (btnW + 4 + fieldW + 4 + btnW);
    minus = semisGroup.removeFromLeft (btnW);
    semisGroup.removeFromLeft (4);
    semisLabel.setBounds (semisGroup.removeFromLeft (fieldW).reduced (2, 4));
    semisGroup.removeFromLeft (4);
    plus = semisGroup.removeFromLeft (btnW);

    mid.removeFromLeft (16);
    auto toneGroup = mid.removeFromLeft (btnW + 4 + btnW);
    toneDown = toneGroup.removeFromLeft (btnW);
    toneGroup.removeFromLeft (4);
    toneUp = toneGroup.removeFromLeft (btnW);

    mid.removeFromLeft (16);
    auto octGroup = mid.removeFromLeft (btnW + 4 + btnW);
    down12 = octGroup.removeFromLeft (btnW);
    octGroup.removeFromLeft (4);
    up12 = octGroup.removeFromLeft (btnW);
    octaveDown = octaveUp = {};

    a.removeFromTop (6);
    statusArea = a.removeFromTop (statusH);

    a.removeFromTop (rowGap);

    auto cells = a.removeFromTop (cellsH);
    const int modeW = 46;
    modeMinor = cells.removeFromRight (modeW);
    modeMajor = cells.removeFromRight (modeW + 4);
    cells.removeFromRight (8);
    const int cellW = juce::jmax (18, cells.getWidth() / 12);
    for (int i = 0; i < 12; ++i)
        keyCell[i] = cells.removeFromLeft (cellW).reduced (1, 0);

    a.removeFromTop (rowGap);

    auto tempo = a.removeFromTop (tempoH);
    a.removeFromTop (rowGap);
    waveArea = a;
    dragOut = tempo.removeFromRight (110);
    tempo.removeFromRight (8);
    saveButton = tempo.removeFromRight (56);
    tempo.removeFromRight (8);
    playButton = tempo.removeFromRight (56);
    tempo.removeFromRight (20);

    bpmDown = tempo.removeFromLeft (38);
    tempo.removeFromLeft (4);
    bpmLabel.setBounds (tempo.removeFromLeft (96).reduced (2, 5));
    tempo.removeFromLeft (4);
    bpmUp = tempo.removeFromLeft (38);
    tempo.removeFromLeft (8);
    bpmSourceArea = tempo.removeFromLeft (96);

    pickButton = dropArea.removeFromRight (104).reduced (0, 14);
}

void MelodyPanel::paint (juce::Graphics& g)
{
    const auto t = theme();

    auto a = getLocalBounds();
    a.removeFromTop (topPad);
    a = a.reduced (pad, 0).withTrimmedBottom (pad);

    // ---- the melody itself ----
    auto drop = a.removeFromTop (dropH);
    g.setColour (dragOver ? t.accent.withAlpha (0.16f) : t.panel);
    g.fillRoundedRectangle (drop.toFloat(), 8.0f);
    g.setColour (dragOver ? t.accent : t.dropBorder);
    g.drawRoundedRectangle (drop.toFloat().reduced (0.5f), 8.0f, 1.0f);

    auto pick = drop.removeFromRight (104).reduced (0, 14);
    g.setColour (t.panelAlt);
    g.fillRoundedRectangle (pick.toFloat(), 6.0f);
    g.setColour (t.hair);
    g.drawRoundedRectangle (pick.toFloat().reduced (0.5f), 6.0f, 1.0f);
    text (g, ar (u8"Choose file"), pick, 14.0f, t.text, juce::Justification::centred, true);

    auto info = drop.reduced (14, 0);
    if (proc.hasMelody())
    {
        text (g, proc.melodyName(), info.removeFromTop (dropH / 2).withTrimmedTop (10),
              15.0f, t.text, juce::Justification::centredLeft, true);
        text (g, juce::String (proc.melodySeconds(), 1) + " s",
              info, 12.0f, t.textMute, juce::Justification::centredLeft);
    }
    else
    {
        text (g, ar (u8"Drop melody here"), info, 15.0f, t.textDim, juce::Justification::centred, false);
    }

    a.removeFromTop (rowGap);

    // ---- the stem row ----
    {
        auto stemRow = a.removeFromTop (stemRowH);
        paintStemRow (g, stemRow);
    }

    a.removeFromTop (rowGap);

    // ---- where it sits, against the singer when one is loaded ----
    {
        auto strip = a.removeFromTop (rangeH);
        paintRange (g, strip);
    }

    a.removeFromTop (rowGap);

    // ---- key: where it is, how far it moved, where it lands ----
    auto keyRow = a.removeFromTop (keyH);
    const auto fromArea = keyRow.removeFromLeft (96);
    const auto toArea = keyRow.removeFromRight (96);

    const int sourceRoot = proc.melodySourceRoot();
    const int targetRoot = proc.melodyTargetRoot();

    auto fullKey = [] (int root, bool minor)
    {
        if (root < 0)
            return juce::String ("-");
        return juce::String (keyName (root, minor)) + (minor ? " min" : " maj");
    };

    // a key that is not known yet is an empty state, and an empty state speaks:
    // a bordered cell with a dash in it, rather than a hyphen floating in space
    const auto keyCell = [&] (juce::Rectangle<int> r, int root, bool minor, juce::Colour col)
    {
        g.setColour (t.panel);
        g.fillRoundedRectangle (r.toFloat(), 6.0f);
        g.setColour (t.hair);
        g.drawRoundedRectangle (r.toFloat().reduced (0.5f), 6.0f, 1.0f);

        if (root < 0)
            text (g, juce::String::fromUTF8 (u8"\u2014"), r, 18.0f, t.textMute, juce::Justification::centred);
        else
            text (g, fullKey (root, minor), r, 20.0f, col, juce::Justification::centred, true);
    };

    keyCell (fromArea, sourceRoot, proc.melodySourceMinor(), t.text);
    keyCell (toArea, targetRoot, proc.melodyTargetMinor(),
             proc.melodySemitones() == 0 ? t.textDim : t.accent);

    const auto button = [&] (juce::Rectangle<int> r, const juce::String& label, bool hot, bool on)
    {
        g.setColour (on ? t.accent : (hot ? t.panelAlt : t.panel));
        g.fillRoundedRectangle (r.toFloat(), 6.0f);
        g.setColour (on ? t.accent : t.hair);
        g.drawRoundedRectangle (r.toFloat().reduced (0.5f), 6.0f, 1.0f);
        text (g, label, r, 15.0f, on ? juce::Colours::white : t.text,
              juce::Justification::centred, true);
    };

    auto mid = keyRow.reduced (96, 0);
    button (minus, "-", hover == 1, false);
    button (plus, "+", hover == 4, false);
    button (toneDown, "-2", hover == 10, false);
    button (toneUp, "+2", hover == 11, false);
    button (down12, "-12", hover == 2, false);
    button (up12, "+12", hover == 3, false);

    const auto unitWord = [&] (juce::Rectangle<int> a, juce::Rectangle<int> b, const juce::String& word)
    {
        auto area = a.getUnion (b).removeFromBottom (12);
        text (g, word, area, 10.5f, t.textMute, juce::Justification::centred);
    };

    unitWord (minus, plus, "st");
    unitWord (toneDown, toneUp, "tone");
    unitWord (down12, up12, "oct");

    a.removeFromTop (6);

    // ---- the line that says what the last change did ----
    {
        auto line = a.removeFromTop (statusH);
        if (status.isNotEmpty())
            text (g, status, line, 12.5f, t.textDim, juce::Justification::centredLeft);
    }

    a.removeFromTop (rowGap);

    // ---- the named target key ----
    auto cells = a.removeFromTop (cellsH);
    auto minorCell = cells.removeFromRight (46);
    auto majorCell = cells.removeFromRight (50);
    cells.removeFromRight (8);

    const int cellW = juce::jmax (18, cells.getWidth() / 12);
    for (int i = 0; i < 12; ++i)
    {
        auto cell = cells.removeFromLeft (cellW).reduced (1, 0);
        const bool on = targetRoot == i;
        g.setColour (on ? t.accent : (hoverKey == i ? t.panelAlt : t.panel));
        g.fillRoundedRectangle (cell.toFloat(), 5.0f);
        g.setColour (on ? t.accent : t.hair);
        g.drawRoundedRectangle (cell.toFloat().reduced (0.5f), 5.0f, 1.0f);
        text (g, juce::String (keyName (i, false)), cell, 11.5f,
              on ? juce::Colours::white : t.text, juce::Justification::centred, false);
    }

    button (majorCell, "major", false, ! proc.melodyTargetMinor() && targetRoot >= 0);
    button (minorCell, "minor", false, proc.melodyTargetMinor() && targetRoot >= 0);

    a.removeFromTop (rowGap);

    // ---- tempo ----
    auto tempo = a.removeFromTop (tempoH);
    auto out = tempo.removeFromRight (110);
    tempo.removeFromRight (8);
    auto save = tempo.removeFromRight (64);
    tempo.removeFromRight (8);
    auto play = tempo.removeFromRight (86);
    tempo.removeFromRight (16);

    auto down = tempo.removeFromLeft (38);
    tempo.removeFromLeft (4);
    auto bpmArea = tempo.removeFromLeft (96);
    tempo.removeFromLeft (4);
    auto up = tempo.removeFromLeft (38);
    tempo.removeFromLeft (8);
    auto sourceArea = tempo.removeFromLeft (96);

    button (down, "-", hover == 5, false);
    button (up, "+", hover == 6, false);

    g.setColour (t.panel);
    g.fillRoundedRectangle (bpmArea.toFloat(), 6.0f);
    g.setColour (t.hair);
    g.drawRoundedRectangle (bpmArea.toFloat().reduced (0.5f), 6.0f, 1.0f);

    const double bpm = proc.melodyBpm();
    if (bpmLabel.getText() != (bpm > 0.0 ? juce::String (bpm, 1) : juce::String ("-")))
        bpmLabel.setText (bpm > 0.0 ? juce::String (bpm, 1) : juce::String ("-"), juce::dontSendNotification);
    bpmLabel.setColour (juce::Label::textColourId, t.text);
    bpmLabel.setColour (juce::Label::backgroundColourId, juce::Colours::transparentBlack);

    const juce::String semis = signedNumber (proc.melodySemitones());
    if (semisLabel.getText() != semis)
        semisLabel.setText (semis, juce::dontSendNotification);
    semisLabel.setColour (juce::Label::textColourId, proc.melodySemitones() == 0 ? t.text : t.accent);
    semisLabel.setColour (juce::Label::backgroundColourId, juce::Colours::transparentBlack);

    button (play, proc.melodyPlaying() ? juce::String::fromUTF8 (u8"\u25a0") : juce::String::fromUTF8 (u8"\u25b6"),
            hover == 7, proc.melodyPlaying());
    // the arrow saves, the chip drags: both are true in a host and in the
    // standalone, where there is no host to drag into
    button (save, juce::String::fromUTF8 (u8"\u2193"), hover == 9, false);
    button (out, ar (u8"Drag"), hover == 8, false);

    // the tempo it arrived at, said once and small: one tempo on screen, and where
    // it came from beside it
    // only when it is a tempo at all: a short clip can make the tracker report a
    // period rather than a rate, and a wrong number beside the tempo is worse than
    // no number
    const double sourceBpm = proc.melodySourceBpm();
    if (sourceBpm >= 20.0 && sourceBpm <= 300.0)
    {
        // the number is wrapped in left-to-right marks: in a right-to-left line the
        // neutral dot inside «80.1» lets the reordering turn it into «1.80», which
        // is how a correct number came out looking wrong
        const auto lrm = juce::String::fromUTF8 (u8"\u200e");
        text (g, ar (u8"from ") + lrm + juce::String (sourceBpm, 1) + lrm, sourceArea,
              11.5f, t.textMute, juce::Justification::centredLeft);
    }

    // ---- what will play, and where the playhead is ----
    if (! waveArea.isEmpty())
    {
        g.setColour (t.panel);
        g.fillRoundedRectangle (waveArea.toFloat(), 8.0f);
        g.setColour (t.hair);
        g.drawRoundedRectangle (waveArea.toFloat().reduced (0.5f), 8.0f, 1.0f);

        auto inner = waveArea.reduced (10, 10);
        const auto& pk = proc.melodyPeaks();
        const int mid = inner.getCentreY();

        for (size_t i = 0; i < pk.size(); ++i)
        {
            const int x = inner.getX() + (int) ((juce::int64) i * inner.getWidth() / (juce::int64) pk.size());
            const int h = juce::jmax (1, (int) (pk[i] * inner.getHeight() * 0.5f));
            g.setColour (t.wave[0]);
            g.fillRect (x, mid - h, juce::jmax (1, inner.getWidth() / (int) juce::jmax ((size_t) 1, pk.size()) - 1), h * 2);
        }

        const double seconds = proc.melodySeconds();
        if (seconds > 0.0)
        {
            const double at = proc.melodyPlayPosition();
            const int x = inner.getX() + (int) (inner.getWidth() * juce::jlimit (0.0, 1.0, at / seconds));
            g.setColour (t.accent);
            g.fillRect (x, inner.getY(), 2, inner.getHeight());

            text (g, juce::String (at, 1) + " / " + juce::String (seconds, 1) + " s",
                  waveArea.reduced (14, 4).removeFromBottom (16), 11.0f, t.textMute,
                  juce::Justification::bottomLeft);
        }
    }
}

void MelodyPanel::paintStemRow (juce::Graphics& g, juce::Rectangle<int> r)
{
    const auto t = theme();

    if (proc.hasStems())
    {
        const int w = 96;
        for (int i = 0; i < StemSeparator::numStems; ++i)
        {
            auto chip = r.removeFromLeft (w).reduced (0, 3);
            const bool hot = hover == 20 + i;
            g.setColour (hot ? t.panelAlt : t.panel);
            g.fillRoundedRectangle (chip.toFloat(), 6.0f);
            g.setColour (t.hair);
            g.drawRoundedRectangle (chip.toFloat().reduced (0.5f), 6.0f, 1.0f);
            text (g, ar (StemSeparator::stemNameAr (i)), chip, 13.0f, t.text, juce::Justification::centred, true);
        }
        return;
    }

    // the empty state is the first thing he sees on a fresh install, so it says
    // what is missing rather than showing nothing
    g.setColour (t.panel);
    g.fillRoundedRectangle (r.toFloat(), 6.0f);
    g.setColour (t.hair);
    g.drawRoundedRectangle (r.toFloat().reduced (0.5f), 6.0f, 1.0f);

    const bool working = proc.stemsState() == Processor::separatingStems;

    const juce::String msg = working
        ? ar (u8"Separating ") + juce::String (juce::roundToInt (proc.separationProgress() * 100.0f)) + "%"
        : ar (u8"No track split yet");

    text (g, msg, r, 12.5f, t.textDim, juce::Justification::centredLeft);
}

juce::String MelodyPanel::keyText() const
{
    const int root = proc.melodyTargetRoot();
    if (root < 0)
        return {};

    return juce::String (keyName (root, proc.melodyTargetMinor()))
           + (proc.melodyTargetMinor() ? " minor" : " major");
}

void MelodyPanel::setStatus (const juce::String& s)
{
    status = s;
    repaint();
}

void MelodyPanel::paintRange (juce::Graphics& g, juce::Rectangle<int> r)
{
    const auto t = theme();

    g.setColour (t.panel);
    g.fillRoundedRectangle (r.toFloat(), 8.0f);
    g.setColour (t.hair);
    g.drawRoundedRectangle (r.toFloat().reduced (0.5f), 8.0f, 1.0f);

    const auto mel = proc.melodyRange();
    const auto singer = proc.singerRange();

    if (! mel.valid)
    {
        text (g, ar (u8"Range unreadable"),
              r.reduced (14, 0), 12.5f, t.textDim, juce::Justification::centredLeft);
        return;
    }

    // the scale runs from the singer's floor to the singer's ceiling when there is
    // a singer, so the melody is read against him rather than on its own
    const bool haveSinger = singer.valid;
    float lo = mel.lowMidi, hi = mel.highMidi;
    if (haveSinger) { lo = juce::jmin (lo, singer.lowMidi); hi = juce::jmax (hi, singer.highMidi); }
    lo -= 1.0f;
    hi += 1.0f;

    auto bar = r.reduced (14, 0).withSizeKeepingCentre (r.getWidth() - 28, 12);
    const auto xFor = [&] (float midi) { return bar.getX() + (int) ((midi - lo) / (hi - lo) * (float) bar.getWidth()); };

    if (haveSinger)
    {
        // his span, as the outer bounds
        auto span = juce::Rectangle<int> (xFor (singer.lowMidi), bar.getY(), xFor (singer.highMidi) - xFor (singer.lowMidi), bar.getHeight());
        // visible in both themes: panel and panelAlt are two greys that barely
        // differ in the light one, and a band nobody can see is not a band
        g.setColour (t.hair.withAlpha (0.9f));
        g.fillRoundedRectangle (span.toFloat(), 6.0f);
        g.setColour (t.textMute.withAlpha (0.5f));
        g.drawRoundedRectangle (span.toFloat().reduced (0.5f), 6.0f, 1.0f);
    }

    // the melody as it stands: its ends, and where its weight sits
    auto ends = juce::Rectangle<int> (xFor (mel.lowMidi), bar.getY() + 2, juce::jmax (2, xFor (mel.highMidi) - xFor (mel.lowMidi)), bar.getHeight() - 4);
    g.setColour (t.wave[0].withAlpha (0.55f));
    g.fillRoundedRectangle (ends.toFloat(), 4.0f);

    auto weight = juce::Rectangle<int> (xFor (mel.tessituraLow), bar.getY() + 1,
                                        juce::jmax (3, xFor (mel.tessituraHigh) - xFor (mel.tessituraLow)), bar.getHeight() - 2);
    g.setColour (t.accent);
    g.fillRoundedRectangle (weight.toFloat(), 5.0f);

    // the two ends named, once each
    const auto nameOf = [] (float midi)
    {
        static const char* n[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
        const int m = (int) std::lround (midi);
        return juce::String (n[((m % 12) + 12) % 12]) + juce::String (m / 12 - 1);
    };

    text (g, nameOf (mel.lowMidi), r.reduced (14, 0).removeFromBottom (16).removeFromLeft (60), 11.0f, t.textMute,
          juce::Justification::bottomLeft);
    text (g, nameOf (mel.highMidi), r.reduced (14, 0).removeFromBottom (16).removeFromRight (60), 11.0f, t.textMute,
          juce::Justification::bottomRight);
}

void MelodyPanel::mouseMove (const juce::MouseEvent& e)
{
    const auto p = e.getPosition();
    int h = -1;
    if (minus.contains (p)) h = 1;
    else if (down12.contains (p)) h = 2;
    else if (up12.contains (p)) h = 3;
    else if (toneDown.contains (p)) h = 10;
    else if (toneUp.contains (p)) h = 11;
    else if (plus.contains (p)) h = 4;
    else if (bpmDown.contains (p)) h = 5;
    else if (bpmUp.contains (p)) h = 6;
    else if (playButton.contains (p)) h = 7;
    else if (dragOut.contains (p)) h = 8;
    else if (saveButton.contains (p)) h = 9;

    for (int i = 0; i < StemSeparator::numStems; ++i)
        if (! stemChip[i].isEmpty() && stemChip[i].contains (p)) h = 20 + i;

    int k = -1;
    for (int i = 0; i < 12; ++i)
        if (keyCell[i].contains (p)) k = i;

    if (h != hover || k != hoverKey)
    {
        hover = h;
        hoverKey = k;
        repaint();
    }
}

void MelodyPanel::mouseExit (const juce::MouseEvent&)
{
    hover = -1;
    hoverKey = -1;
    repaint();
}

void MelodyPanel::mouseDown (const juce::MouseEvent& e)
{
    const auto p = e.getPosition();

    for (int i = 0; i < StemSeparator::numStems; ++i)
        if (! stemChip[i].isEmpty() && stemChip[i].contains (p))
        {
            proc.loadMelodyFromStem (i);
            repaint();
            return;
        }

    if (pickButton.contains (p)) { openChooser(); return; }
    if (playButton.contains (p)) { proc.toggleMelodyPlay(); repaint(); return; }
    if (dragOut.contains (p)) { startDragOut(); return; }
    if (saveButton.contains (p)) { saveToDisk(); return; }

    if (minus.contains (p)) { nudge (-1); return; }
    if (plus.contains (p)) { nudge (1); return; }
    if (toneDown.contains (p)) { nudge (-2); return; }
    if (toneUp.contains (p)) { nudge (2); return; }
    if (down12.contains (p)) { nudge (-12); return; }
    if (up12.contains (p)) { nudge (12); return; }

    if (bpmDown.contains (p)) { nudgeBpm (-1.0); return; }
    if (bpmUp.contains (p)) { nudgeBpm (1.0); return; }

    if (modeMajor.contains (p) || modeMinor.contains (p))
    {
        const int root = proc.melodyTargetRoot();
        if (root >= 0)
        {
            proc.setMelodyTargetKey (root, modeMinor.contains (p));
            const auto key = keyText();
            if (key.isNotEmpty())
                setStatus ("Key set to " + key);
        }
        repaint();
        return;
    }

    for (int i = 0; i < 12; ++i)
        if (keyCell[i].contains (p))
        {
            proc.setMelodyTargetKey (i, proc.melodyTargetMinor());
            const auto key = keyText();
            if (key.isNotEmpty())
                setStatus ("Key set to " + key);
            repaint();
            return;
        }
}

void MelodyPanel::nudge (int semitones)
{
    if (! proc.hasMelody())
        return;

    proc.setMelodySemitones (proc.melodySemitones() + semitones);

    const juce::String dir = semitones > 0 ? "+" : "-";
    const int amount = std::abs (semitones);

    juce::String what;
    if (amount == 1)       what = "1 semitone";
    else if (amount == 2)  what = "2 semitones (tone)";
    else if (amount == 12) what = "12 (octave)";
    else                   what = juce::String (amount) + " semitones";

    const auto key = keyText();
    setStatus (dir + what + (key.isNotEmpty() ? " " + arrow() + " " + key : juce::String()));
}

void MelodyPanel::nudgeBpm (double delta)
{
    if (! proc.hasMelody())
        return;

    const double now = proc.melodyBpm();
    proc.setMelodyBpm ((now > 0.0 ? now : proc.melodySourceBpm()) + delta);
    repaint();
}

void MelodyPanel::openChooser()
{
    chooser.launchAsync (juce::FileBrowserComponent::openMode
                         | juce::FileBrowserComponent::canSelectFiles,
                         [this] (const juce::FileChooser& fc)
                         {
                             const auto f = fc.getResult();
                             if (f.existsAsFile())
                             {
                                 proc.loadMelody (f);
                                 repaint();
                             }
                         });
}

void MelodyPanel::startDragOut()
{
    if (! proc.hasMelody())
        return;

    const auto f = proc.melodyWavFile();
    if (f.existsAsFile())
        juce::DragAndDropContainer::performExternalDragDropOfFiles ({ f.getFullPathName() }, true, this);
}

void MelodyPanel::saveToDisk()
{
    if (! proc.hasMelody())
        return;

    const auto suggested = juce::File::getSpecialLocation (juce::File::userMusicDirectory)
                               .getChildFile (proc.melodyFileName());

    saver = std::make_unique<juce::FileChooser> (juce::String::fromUTF8 (u8"Save melody"),
                                                 suggested, "*.wav");

    saver->launchAsync (juce::FileBrowserComponent::saveMode
                        | juce::FileBrowserComponent::canSelectFiles
                        | juce::FileBrowserComponent::warnAboutOverwriting,
                        [this] (const juce::FileChooser& fc)
                        {
                            auto f = fc.getResult();
                            if (f == juce::File())
                                return;

                            if (! f.hasFileExtension ("wav"))
                                f = f.withFileExtension ("wav");

                            proc.saveMelodyTo (f);
                        });
}

bool MelodyPanel::isInterestedInFileDrag (const juce::StringArray& files)
{
    if (files.isEmpty())
        return false;

    const auto ext = juce::File (files[0]).getFileExtension().toLowerCase();
    return ext == ".wav" || ext == ".mp3" || ext == ".flac" || ext == ".aiff" || ext == ".aif";
}

void MelodyPanel::filesDropped (const juce::StringArray& files, int, int)
{
    dragOver = false;

    if (files.isEmpty())
        return;

    const juce::File f (files[0]);
    if (f.existsAsFile())
        proc.loadMelody (f);

    repaint();
}

void MelodyPanel::fileDragEnter (const juce::StringArray&, int, int) { dragOver = true; repaint(); }
void MelodyPanel::fileDragExit (const juce::StringArray&) { dragOver = false; repaint(); }

bool MelodyPanel::isInterestedInDragSource (const SourceDetails& d)
{
    return d.description.toString().startsWith ("stem:");
}

void MelodyPanel::itemDropped (const SourceDetails& d)
{
    const int stem = d.description.toString().fromFirstOccurrenceOf (":", false, false).getIntValue();
    proc.loadMelodyFromStem (stem);
    repaint();
}

void MelodyPanel::timerCallback()
{
    repaint();
}
}
