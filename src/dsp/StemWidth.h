#pragma once

namespace frts
{
// How wide a stem's file should be. The source decides first: a mono source can
// only produce mono stems. On a stereo source the row's mono/stereo choice is
// real, and mono means a genuine single-channel file, not a label.
inline int stemChannelsFor (int sourceChannels, bool mono)
{
    if (sourceChannels <= 1)
        return 1;
    return mono ? 1 : 2;
}

// What the row may offer: a mono source cannot be switched to stereo, because
// there is no second channel to invent.
inline bool stemWidthChoiceAllowed (int sourceChannels)
{
    return sourceChannels > 1;
}
}
