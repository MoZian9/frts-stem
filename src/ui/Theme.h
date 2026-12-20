#pragma once
#include <juce_graphics/juce_graphics.h>

namespace frts
{
struct Theme
{
    juce::Colour win, bar, border, hair, panel, panelAlt, tabOn, text, textDim, textMute,
                 accent, accentSoft, dropBorder, handleTop, handleBot, handleBorder, wave[4];

    static Theme dark()
    {
        Theme t;
        t.win         = juce::Colour (0xff0c0d10);
        t.bar         = juce::Colour (0xff0c0d10);
        t.border      = juce::Colour (0xff22262e);
        t.hair        = juce::Colour (0xff1a1e25);
        t.panel       = juce::Colour (0xff101318);
        t.panelAlt    = juce::Colour (0xff111419);
        t.tabOn       = juce::Colour (0xff1a1f27);
        t.text        = juce::Colour (0xffe9ebef);
        t.textDim     = juce::Colour (0xff8a9099);
        t.textMute    = juce::Colour (0xff6b717b);
        t.accent      = juce::Colour (0xffd8322f);
        t.accentSoft  = juce::Colour (0x22d8322f);
        t.dropBorder  = juce::Colour (0xff333945);
        t.handleTop   = juce::Colour (0xff20252e);
        t.handleBot   = juce::Colour (0xff161a20);
        t.handleBorder= juce::Colour (0xff343b45);
        t.wave[0]     = juce::Colour (0xffcf514b);
        t.wave[1]     = juce::Colour (0xffc08f52);
        t.wave[2]     = juce::Colour (0xff5b84c4);
        t.wave[3]     = juce::Colour (0xff4c9a72);
        return t;
    }

    static Theme light()
    {
        Theme t;
        t.win         = juce::Colour (0xfffcfcfd);
        t.bar         = juce::Colour (0xfffcfcfd);
        t.border      = juce::Colour (0xffe2e6ec);
        t.hair        = juce::Colour (0xffe6e9ee);
        t.panel       = juce::Colour (0xfff7f8fa);
        t.panelAlt    = juce::Colour (0xffffffff);
        t.tabOn       = juce::Colour (0xffeceef2);
        t.text        = juce::Colour (0xff14171c);
        t.textDim     = juce::Colour (0xff5f6773);
        t.textMute    = juce::Colour (0xff7a828e);
        t.accent      = juce::Colour (0xffc62b27);
        t.accentSoft  = juce::Colour (0x1ac62b27);
        t.dropBorder  = juce::Colour (0xffc9cfd8);
        t.handleTop   = juce::Colour (0xffffffff);
        t.handleBot   = juce::Colour (0xfff2f4f7);
        t.handleBorder= juce::Colour (0xffd8dce3);
        t.wave[0]     = juce::Colour (0xffc4463f);
        t.wave[1]     = juce::Colour (0xffa8762f);
        t.wave[2]     = juce::Colour (0xff3d69ac);
        t.wave[3]     = juce::Colour (0xff377f5b);
        return t;
    }
};
}
