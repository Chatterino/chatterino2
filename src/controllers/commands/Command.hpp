// SPDX-FileCopyrightText: 2018 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#pragma once

#include "util/RapidjsonHelpers.hpp"

#include <pajlada/serialize.hpp>
#include <QString>

namespace chatterino {

struct Command {
    QString name;
    QString func;
    bool showInMsgContextMenu{};
    /// If set, the output of this command is sent as a Twitch reply to the
    /// message the command was executed on (right click -> Execute command).
    bool replyToMessage{};

    Command() = default;
    explicit Command(const QString &text);
    Command(const QString &name, const QString &func,
            bool showInMsgContextMenu = false, bool replyToMessage = false);

    QString toString() const;
};

}  // namespace chatterino

namespace pajlada {

template <>
struct Serialize<chatterino::Command> {
    static rapidjson::Value get(const chatterino::Command &value,
                                rapidjson::Document::AllocatorType &a)
    {
        rapidjson::Value ret(rapidjson::kObjectType);

        chatterino::rj::set(ret, "name", value.name, a);
        chatterino::rj::set(ret, "func", value.func, a);
        chatterino::rj::set(ret, "showInMsgContextMenu",
                            value.showInMsgContextMenu, a);
        chatterino::rj::set(ret, "replyToMessage", value.replyToMessage, a);

        return ret;
    }
};

template <>
struct Deserialize<chatterino::Command> {
    static chatterino::Command get(const rapidjson::Value &value,
                                   bool *error = nullptr)
    {
        chatterino::Command command;

        if (!value.IsObject())
        {
            PAJLADA_REPORT_ERROR(error);
            return command;
        }

        if (!chatterino::rj::getSafe(value, "name", command.name))
        {
            PAJLADA_REPORT_ERROR(error);
            return command;
        }
        if (!chatterino::rj::getSafe(value, "func", command.func))
        {
            PAJLADA_REPORT_ERROR(error);
            return command;
        }
        if (!chatterino::rj::getSafe(value, "showInMsgContextMenu",
                                     command.showInMsgContextMenu))
        {
            command.showInMsgContextMenu = false;

            PAJLADA_REPORT_ERROR(error);

            return command;
        }
        if (!chatterino::rj::getSafe(value, "replyToMessage",
                                     command.replyToMessage))
        {
            // optional, older configs don't have this key
            command.replyToMessage = false;
        }

        return command;
    }
};

}  // namespace pajlada
