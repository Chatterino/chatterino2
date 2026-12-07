// SPDX-FileCopyrightText: 2022 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#pragma once

#include <QStringList>
#include <QtContainerFwd>

#include <memory>

namespace chatterino {

class Channel;
using ChannelPtr = std::shared_ptr<Channel>;
class TwitchChannel;
class TwitchAccount;

struct CommandContext {
    QStringList words;

    /// The channel the command was executed in.
    ///
    /// Can be null if the command was executed outside of a channel context.
    ChannelPtr channel;

    /// The Twitch channel the command was executed in.
    ///
    /// Can be null if the command was executed outside of a channel context, or if `channel` is not a Twitch channel.
    TwitchChannel *twitchChannel;

    /// The Twitch user that executed the command.
    ///
    /// If the user is not logged in, it returns a dummy anonymous account.
    std::shared_ptr<TwitchAccount> executor;
};

}  // namespace chatterino
