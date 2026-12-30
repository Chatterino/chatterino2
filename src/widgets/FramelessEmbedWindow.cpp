// SPDX-FileCopyrightText: 2021 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#include "widgets/FramelessEmbedWindow.hpp"

#include "Application.hpp"
#include "providers/twitch/TwitchIrcServer.hpp"
#include "util/Twitch.hpp"
#include "widgets/splits/Split.hpp"

#include <QHBoxLayout>
#include <QJsonDocument>
#include <QMessageBox>

#ifdef USEWINSDK
#    include "Windows.h"
#endif

namespace {

#ifdef USEWINSDK
HWND toHwnd(unsigned long long windowId)
{
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast,performance-no-int-to-ptr)
    return reinterpret_cast<HWND>(windowId);
}
#endif

}  // namespace

namespace chatterino {

FramelessEmbedWindow::FramelessEmbedWindow(
    std::optional<unsigned long long> parentWindowId)
    : BaseWindow({BaseWindow::Frameless, BaseWindow::DisableLayoutSave})
    , parentWindowId_(parentWindowId)
{
    this->split_ = new Split((QWidget *)nullptr);
    auto *layout = new QHBoxLayout;
    layout->setContentsMargins(0, 0, 0, 0);
    // The window we're embedded in decides our size. Without this, the split's
    // minimum width (e.g. a long stream title) would become the window's.
    this->split_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
    layout->addWidget(this->split_);

    this->getLayoutContainer()->setLayout(layout);

#ifdef USEWINSDK
    this->parentCheckTimer_.setInterval(1000);
    QObject::connect(&this->parentCheckTimer_, &QTimer::timeout, this, [this] {
        auto *parent = toHwnd(*this->parentWindowId_);
        // Windows destroys our window along with its parent, and may reuse
        // the parent's handle, so check that we're still its child.
        if (::IsWindow(parent) == FALSE ||
            ::GetAncestor(toHwnd(this->winId()), GA_PARENT) != parent)
        {
            this->parentCheckTimer_.stop();
            this->parentLost.invoke();
        }
    });
#endif
}

void FramelessEmbedWindow::setChannel(ChannelPtr channel)
{
    this->split_->setChannel(std::move(channel));
}

void FramelessEmbedWindow::setEmbeddedBounds(QRect bounds)
{
#ifdef USEWINSDK
    if (!this->embedded_)
    {
        return;
    }

    // Stay inside the parent, which also keeps a bad size from allocating a
    // huge window.
    RECT client{};
    if (::GetClientRect(toHwnd(*this->parentWindowId_), &client) == FALSE)
    {
        return;
    }
    bounds = bounds.intersected(QRect(0, 0, client.right, client.bottom));
    if (bounds.isEmpty())
    {
        return;
    }

    ::MoveWindow(toHwnd(this->winId()), bounds.x(), bounds.y(), bounds.width(),
                 bounds.height(), TRUE);
#else
    (void)bounds;
#endif
}

#ifdef USEWINSDK
bool FramelessEmbedWindow::nativeEvent(const QByteArray &eventType,
                                       void *message, qintptr *result)
{
    MSG *msg = reinterpret_cast<MSG *>(message);

    if (msg->message == WM_COPYDATA)
    {
        auto data = reinterpret_cast<COPYDATASTRUCT *>(msg->lParam);

        // no idea why I have to read it to a string and then encode it back to utf-8
        auto str = QString::fromUtf8(reinterpret_cast<char *>(data->lpData),
                                     int(data->cbData));
        auto doc = QJsonDocument::fromJson(str.toUtf8());

        auto root = doc.object();
        if (root.value("type").toString() == "set-channel")
        {
            if (root.value("provider").toString() == "twitch")
            {
                auto channelName = root.value("channel-name").toString();

                // The name ends up in raw IRC commands.
                auto match = twitchUserNameRegexp().match(channelName);
                if (match.hasMatch() &&
                    match.capturedLength() == channelName.length())
                {
                    this->setChannel(
                        getApp()->getTwitch()->getOrAddChannel(channelName));
                }
            }
        }
    }

    return BaseWidget::nativeEvent(eventType, message, result);
}

void FramelessEmbedWindow::showEvent(QShowEvent *)
{
    if (!this->parentWindowId_ || this->embedded_)
    {
        return;
    }

    if (auto *parentHwnd = toHwnd(*this->parentWindowId_))
    {
        auto handle = reinterpret_cast<HWND>(this->winId());
        if (!::SetParent(handle, parentHwnd))
        {
            this->parentLost.invoke();
            return;
        }
        this->embedded_ = true;
        this->parentCheckTimer_.start();

        QJsonDocument doc;
        QJsonObject root;
        root.insert("type", "created-window");
        root.insert(
            "window-id",
            QString::number(reinterpret_cast<unsigned long long>(handle)));
        doc.setObject(root);
        auto json = doc.toJson();
        json.append('\0');

        COPYDATASTRUCT cds;
        cds.cbData = static_cast<DWORD>(json.size());
        cds.lpData = json.data();

        ::SendMessage(parentHwnd, WM_COPYDATA, reinterpret_cast<WPARAM>(handle),
                      reinterpret_cast<LPARAM>(&cds));
    }
}
#endif

}  // namespace chatterino
