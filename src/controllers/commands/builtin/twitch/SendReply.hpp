// SPDX-FileCopyrightText: 2023 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#pragma once

class QString;

namespace chatterino {

struct CommandContext;

}  // namespace chatterino

namespace chatterino::commands {

QString sendReply(const CommandContext &ctx);

/// /replyto <message-id> <message>
QString sendReplyToID(const CommandContext &ctx);

}  // namespace chatterino::commands
