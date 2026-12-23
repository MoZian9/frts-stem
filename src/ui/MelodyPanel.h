// The melody workspace: one melody of its own, moved to any key and any tempo.
// Labels and values only, like the rest of the window.

#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "PluginProcessor.h"
#include "Theme.h"

namespace frts
{
class MelodyPanel : public juce::Component,
                    public juce::FileDragAndDropTarget,
                    public juce::DragAndDropTarget,
                    private juce::Timer
{
public:
    explicit MelodyPanel (Processor&);
    ~MelodyPanel() override = default;

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;

    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void filesDropped (const juce::StringArray&, int, int) override;
    void fileDragEnter (const juce::StringArray&, int, int) override;
    void fileDragExit (const juce::StringArray&) override;

    bool isInterestedInDragSource (const SourceDetails&) override;
    void itemDropped (const SourceDetails&) override;

    // The same path the ± buttons take, for the snapshot tool: a shot of the
    // status line has to come from the code that writes it, not from a copy.
    void nudge (int semitones);

private:
    void timerCallback() override;
    Theme theme() const;
    void openChooser();
    void startDragOut();
    void saveToDisk();
    void paintStemRow (juce::Graphics&, juce::Rectangle<int>);
    void paintRange (juce::Graphics&, juce::Rectangle<int>);
    juce::String keyText() const;
    void setStatus (const juce::String&);
    void nudgeBpm (double delta);
    static void text (juce::Graphics&, const juce::String&, juce::Rectangle<int>, float,
                      juce::Colour, juce::Justification = juce::Justification::centred,
                      bool bold = false);

    Processor& proc;
    juce::FileChooser chooser { juce::String::fromUTF8 (u8"\u0627\u062e\u062a\u064a\u0627\u0631 \u0645\u0644\u0641 \u0635\u0648\u062a\u064a"),
                                juce::File(), "*.wav;*.mp3;*.flac;*.aiff;*.aif", true };
    std::unique_ptr<juce::FileChooser> saver;

    juce::Label semisLabel, bpmLabel;

    juce::Rectangle<int> rangeStrip, bpmSourceArea, toneDown, toneUp, statusArea;
    juce::String status;
    juce::Rectangle<int> stemChip[StemSeparator::numStems], stemNote;
    juce::Rectangle<int> dropArea, pickButton, minus, plus, down12, up12, octaveDown, octaveUp, waveArea, saveButton,
                         keyCell[12], modeMajor, modeMinor, playButton, dragOut, bpmDown, bpmUp;

    bool dragOver = false;
    int  hover = -1;
    int  hoverKey = -1;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MelodyPanel)
};
}
