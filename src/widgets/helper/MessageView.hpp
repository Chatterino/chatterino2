// SPDX-FileCopyrightText: 2024 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#pragma once

#include "messages/layouts/MessageLayoutContext.hpp"
#include "messages/Message.hpp"
#include "messages/MessageElement.hpp"
#include "messages/Selection.hpp"
#include "widgets/BaseWidget.hpp"

#include <pajlada/signals/scoped-connection.hpp>
#include <QWidget>

#include <optional>

namespace chatterino {

class MessageLayout;

/// MessageView is a fixed-width widget that displays a single message.
/// For the message to be rendered, you must call setWidth.
class MessageView : public BaseWidget
{
    Q_OBJECT

public:
    MessageView();
    ~MessageView() override;
    MessageView(const MessageView &) = delete;
    MessageView(MessageView &&) = delete;
    MessageView &operator=(const MessageView &) = delete;
    MessageView &operator=(MessageView &&) = delete;

    /// Shows the text of `message` on a single line (e.g. reply previews)
    void setMessage(const MessagePtr &message);
    /// Shows the elements of `message` matching `flags`, wrapping as needed
    void setFullMessage(const MessagePtr &message, MessageElementFlags flags);
    void clearMessage();

    void setWidth(int width);

    /// Allow selecting and copying text. Off by default.
    void setSelectable(bool selectable);

protected:
    void paintEvent(QPaintEvent *event) override;
    void themeChangedEvent() override;
    void scaleChangedEvent(float newScale) override;
    void keyPressEvent(QKeyEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;

private:
    void createMessageLayout();
    void layoutMessage();
    void updateColors();

    MessagePtr message_;
    std::unique_ptr<MessageLayout> messageLayout_;

    MessageColors messageColors_;
    MessagePreferences messagePreferences_;

    int width_{};

    /// Set when showing a full message instead of a single line preview
    std::optional<MessageElementFlags> fullMessageFlags_;

    Selection selection_;
    bool selectable_ = false;
    bool selecting_ = false;

    pajlada::Signals::ScopedConnection gifConnection_;
    bool gifConnected_ = false;
};

}  // namespace chatterino
