// SPDX-FileCopyrightText: 2023 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#pragma once

class QString;

namespace chatterino {

struct CommandContext;
class TwitchChannel;

}  // namespace chatterino

namespace chatterino::commands {

QString sendReply(const CommandContext &ctx);

/// Creates a local reply thread if the message is known and has none yet.
void sendReplyToMessageID(TwitchChannel &twitchChannel,
                          const QString &messageID, const QString &text);

/// /replyto <message-id> <message>
QString sendReplyToID(const CommandContext &ctx);

}  // namespace chatterino::commands
