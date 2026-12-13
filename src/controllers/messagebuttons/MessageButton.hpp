// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#pragma once

#include "util/RapidjsonHelpers.hpp"

#include <pajlada/serialize.hpp>
#include <QString>
#include <QUrl>
#include <QUuid>

#include <memory>
#include <optional>

namespace chatterino {

class Image;
using ImagePtr = std::shared_ptr<Image>;

/// A user-defined button that's shown next to chat messages.
///
/// Unlike moderation buttons, message buttons are defined globally and then
/// enabled per split (similar to filters). They're shown independently of
/// moderation mode and the user's permissions in the channel.
class MessageButton
{
public:
    MessageButton(const QString &name, const QString &action,
                  const QUrl &iconPath = {}, const QUuid &id = {});

    bool operator==(const MessageButton &other) const;

    const QUuid &id() const;
    const QString &name() const;
    /// The command that's executed when the button is clicked. Supports the
    /// same variables as moderation buttons (e.g. {msg.id}, {user.name}).
    const QString &action() const;
    const QUrl &iconPath() const;

    /// Text shown in the button if no icon is set (first line)
    const QString &line1() const;
    /// Text shown in the button if no icon is set (second line)
    const QString &line2() const;
    const std::optional<ImagePtr> &image() const;

private:
    QUuid id_;
    QString name_;
    QString action_;
    QUrl iconPath_;

    QString line1_;
    QString line2_;
    mutable std::optional<ImagePtr> image_;
};

}  // namespace chatterino

namespace pajlada {

template <>
struct Serialize<chatterino::MessageButton> {
    static rapidjson::Value get(const chatterino::MessageButton &value,
                                rapidjson::Document::AllocatorType &a)
    {
        rapidjson::Value ret(rapidjson::kObjectType);

        chatterino::rj::set(ret, "id",
                            value.id().toString(QUuid::WithoutBraces), a);
        chatterino::rj::set(ret, "name", value.name(), a);
        chatterino::rj::set(ret, "action", value.action(), a);
        chatterino::rj::set(ret, "icon", value.iconPath().toString(), a);

        return ret;
    }
};

template <>
struct Deserialize<chatterino::MessageButton> {
    static chatterino::MessageButton get(const rapidjson::Value &value,
                                         bool *error = nullptr)
    {
        if (!value.IsObject())
        {
            PAJLADA_REPORT_ERROR(error)
            return chatterino::MessageButton(QString(), QString());
        }

        QString id;
        QString name;
        QString action;
        QString icon;
        chatterino::rj::getSafe(value, "id", id);
        chatterino::rj::getSafe(value, "name", name);
        chatterino::rj::getSafe(value, "action", action);
        chatterino::rj::getSafe(value, "icon", icon);

        return chatterino::MessageButton(name, action, QUrl(icon),
                                         QUuid::fromString(id));
    }
};

}  // namespace pajlada
