// SPDX-FileCopyrightText: 2021 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#pragma once

#include "widgets/BaseWindow.hpp"

#include <pajlada/signals/signal.hpp>
#include <QRect>
#include <QTimer>

#include <memory>
#include <optional>

namespace chatterino {

class Channel;
using ChannelPtr = std::shared_ptr<Channel>;
class Split;

/// A frameless window with one split. On Windows, it embeds itself into the
/// native window `parentWindowId` when it's shown.
class FramelessEmbedWindow : public BaseWindow
{
public:
    explicit FramelessEmbedWindow(
        std::optional<unsigned long long> parentWindowId);

    void setChannel(ChannelPtr channel);

    /// Moves the window, in the parent window's client coordinates and in
    /// physical pixels.
    void setEmbeddedBounds(QRect bounds);

    /// Invoked when the window couldn't be embedded or its parent window is
    /// gone.
    pajlada::Signals::NoArgSignal parentLost;

protected:
#ifdef USEWINSDK

    bool nativeEvent(const QByteArray &eventType, void *message,
                     qintptr *result) override;

    void showEvent(QShowEvent *event) override;
#endif

private:
    Split *split_{};
    std::optional<unsigned long long> parentWindowId_;
    bool embedded_{};
    QTimer parentCheckTimer_;
};

}  // namespace chatterino
