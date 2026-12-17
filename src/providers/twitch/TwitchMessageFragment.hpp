// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#pragma once

#include <QString>

namespace chatterino {

/// A consecutive part of a Twitch message's text
struct TwitchMessageFragment {
    QString text;
    /// Empty if this fragment is not a Twitch emote
    QString emoteID;
};

}  // namespace chatterino
