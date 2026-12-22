// The matching workspace: a vocal and a melody, and how far one has to move to
// sit on the other. Labels and values only, like the rest of the window.

#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "PluginProcessor.h"
#include "Theme.h"

namespace frts
{
class MatchPanel : public juce::Component,
                   public juce::FileDragAndDropTarget,
                   public juce::DragAndDropTarget,
                   private juce::Timer
{
public:
    explicit MatchPanel (Processor&);
    ~MatchPanel() override = default;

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

private:
    void timerCallback() override;
    Theme theme() const;
    void openChooser (int side);
    void startDragOut (int side);
    void saveToDisk (int side);
    void nudge (int delta);
    void takeNeeded();
    void paintRange (juce::Graphics&, juce::Rectangle<int>);
    static void text (juce::Graphics&, const juce::String&, juce::Rectangle<int>, float,
                      juce::Colour, juce::Justification = juce::Justification::centred,
                      bool bold = false);

    Processor& proc;

    juce::FileChooser chooser { juce::String::fromUTF8 (u8"\u0627\u062e\u062a\u064a\u0627\u0631 \u0645\u0644\u0641 \u0635\u0648\u062a\u064a"),
                                juce::File(), "*.wav;*.mp3;*.flac;*.aiff;*.aif", true };
    std::unique_ptr<juce::FileChooser> saver;

    juce::Rectangle<int> needsCellArea, appliedCellArea, appliedValueArea, rangeStrip;
    juce::Rectangle<int> card[2], pick[2], save[2], dragOut[2], wave[2],
                         stemChip[2][StemSeparator::numStems], stemNote[2],
                         dirA, dirB, minus, plus, fitBar, fitBadge;

    int dropTarget = -1;
    bool dragOver = false;
    int  hover = -1;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MatchPanel)
};
}
