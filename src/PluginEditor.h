#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "PluginProcessor.h"
#include "ui/Theme.h"
#include "ui/MelodyPanel.h"
#include "ui/MatchPanel.h"

namespace frts
{
class Editor : public juce::AudioProcessorEditor,
               public juce::FileDragAndDropTarget,
               private juce::Timer
{
public:
    explicit Editor (Processor&);
    ~Editor() override = default;

    // The panel behind the cherry, opened by the snapshot tool so its pixels are
    // seen rather than assumed.
    void setInfoOpenForTest (bool open) { infoOpen = open; repaint(); }

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;

    bool isInterestedInFileDrag (const juce::StringArray& files) override;
    void filesDropped (const juce::StringArray& files, int x, int y) override;
    void fileDragEnter (const juce::StringArray&, int, int) override;
    void fileDragExit (const juce::StringArray&) override;
    void fileDragMove (const juce::StringArray&, int, int) override;

private:
    void timerCallback() override;
    Theme theme() const;
    bool  useLight() const;

    void paintBar (juce::Graphics&, juce::Rectangle<int>);
    void paintReadouts (juce::Graphics&, juce::Rectangle<int>, bool big);
    void paintJobs (juce::Graphics&, juce::Rectangle<int>);
    void paintSource (juce::Graphics&, juce::Rectangle<int>);
    void paintStems (juce::Graphics&, juce::Rectangle<int>);
    void paintEmptyStems (juce::Graphics&, juce::Rectangle<int>);
    void paintFooter (juce::Graphics&, juce::Rectangle<int>);
    void paintUpdate (juce::Graphics&, juce::Rectangle<int>);
    void paintInfoCard (juce::Graphics&);
    void paintDragHint (juce::Graphics&);

    static void text (juce::Graphics&, const juce::String&, juce::Rectangle<int>,
                      float height, juce::Colour, juce::Justification = juce::Justification::centredRight,
                      bool bold = false);

    Processor& proc;
    juce::Image mark;
    juce::Image cherries;

    void openChooser();
    void startDragOut (int stem);
    void saveStem (int stem);
    void toggleRecord();
    void loadAndSeparate (const juce::File& f);

    std::unique_ptr<juce::FileChooser> stemSaver;
    juce::FileChooser chooser { juce::String::fromUTF8 (u8"\u0627\u062e\u062a\u064a\u0627\u0631 \u0645\u0644\u0641 \u0635\u0648\u062a\u064a"),
                                juce::File(), "*.wav;*.mp3;*.flac;*.aiff;*.aif", true };

    std::unique_ptr<MelodyPanel> melody;
    std::unique_ptr<MatchPanel> match;
    juce::Rectangle<int> tabArea[3], themeArea[3], dropArea, fileArea, recArea, playArea,
                         pickButton, handleArea[4], msArea[4], stemPlayArea[4], saveArea[4], updateButton, checkButton, infoButton, clearButton, resetButton,
                         backButton, reanalyseButton, muteArea[4], faderArea[4], tempoUp, tempoDown, keyRel;
    bool dragActive = false, dragOverDrop = false;
    int  pendingLoad = -1;                 // 1 = replace the loaded track, 0 = keep it
    juce::File pendingFile;
    int hoverTheme = -1;
    bool infoOpen = false;
    juce::Rectangle<int> infoCard;
    bool resetConfirm = false;

    int scrollY = 0;
    juce::Rectangle<int> listArea, scrollBar;
    bool scrollDrag = false;
    int scrollDragStartY = 0, scrollDragStartScroll = 0;
    int dragStem = -1;
    bool wasAnalysing = false;
    int wasStemState = -1;
    int wasUpdateState = -1;
    int dragFader = -1;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Editor)
};
}
