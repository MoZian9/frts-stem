#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "PluginProcessor.h"
#include "ui/Theme.h"

namespace frts
{
class Editor : public juce::AudioProcessorEditor,
               public juce::FileDragAndDropTarget,
               private juce::Timer
{
public:
    explicit Editor (Processor&);
    ~Editor() override = default;

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;

    bool isInterestedInFileDrag (const juce::StringArray& files) override;
    void filesDropped (const juce::StringArray& files, int x, int y) override;

private:
    void timerCallback() override;
    Theme theme() const;
    bool  useLight() const;

    void paintBar (juce::Graphics&, juce::Rectangle<int>);
    void paintReadouts (juce::Graphics&, juce::Rectangle<int>);
    void paintJobs (juce::Graphics&, juce::Rectangle<int>);
    void paintSource (juce::Graphics&, juce::Rectangle<int>);
    void paintStems (juce::Graphics&, juce::Rectangle<int>);
    void paintFooter (juce::Graphics&, juce::Rectangle<int>);

    static void text (juce::Graphics&, const juce::String&, juce::Rectangle<int>,
                      float height, juce::Colour, juce::Justification = juce::Justification::centredRight,
                      bool bold = false);

    Processor& proc;
    juce::Image mark;

    juce::Rectangle<int> tabArea[3], themeArea[3], dropArea, fileArea, recArea, handleArea[4];

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Editor)
};
}
