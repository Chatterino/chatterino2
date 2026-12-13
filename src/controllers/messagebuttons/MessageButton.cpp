// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#include "controllers/messagebuttons/MessageButton.hpp"

#include "debug/AssertInGuiThread.hpp"
#include "messages/Image.hpp"

#include <QRegularExpression>

namespace chatterino {

MessageButton::MessageButton(const QString &name, const QString &action,
                             const QUrl &iconPath, const QUuid &id)
    : id_(id.isNull() ? QUuid::createUuid() : id)
    , name_(name)
    , action_(action)
{
    static const QRegularExpression replaceRegex("[!/.]");

    // Use the name for the text shown in the button, fall back to the action
    QString label = name.trimmed().isEmpty() ? action : name;
    label.replace(replaceRegex, "");
    label = label.trimmed();

    this->line1_ = label.mid(0, 2);
    this->line2_ = label.mid(2, 2);

    if (iconPath.isValid())
    {
        this->iconPath_ = iconPath;
    }
}

bool MessageButton::operator==(const MessageButton &other) const
{
    return this == std::addressof(other);
}

const QUuid &MessageButton::id() const
{
    return this->id_;
}

const QString &MessageButton::name() const
{
    return this->name_;
}

const QString &MessageButton::action() const
{
    return this->action_;
}

const QUrl &MessageButton::iconPath() const
{
    return this->iconPath_;
}

const QString &MessageButton::line1() const
{
    return this->line1_;
}

const QString &MessageButton::line2() const
{
    return this->line2_;
}

const std::optional<ImagePtr> &MessageButton::image() const
{
    assertInGuiThread();
    if (!this->image_.has_value() && this->iconPath_.isValid())
    {
        this->image_ = Image::fromUrl({this->iconPath_.toString()});
    }

    return this->image_;
}

}  // namespace chatterino
