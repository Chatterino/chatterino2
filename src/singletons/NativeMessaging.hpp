// SPDX-FileCopyrightText: 2018 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#pragma once

#include "common/Atomic.hpp"
#include "util/Expected.hpp"

#include <QJsonObject>
#include <QJsonValue>
#include <QRect>
#include <QString>
#include <QThread>

#include <optional>
#include <vector>

namespace chatterino::nm::detail {

ExpectedStr<void> writeManifestTo(QString directory, const QString &nmDirectory,
                                  const QString &filename,
                                  const QJsonDocument &json);

#ifndef Q_OS_WIN
/// Parse `path` by replacing '~', '$XDG_CONFIG_HOME' and '$XDG_DATA_HOME'
/// with their respective values.
/// Returns nullopt if the path is empty or relative.
std::optional<QString> parseCustomPath(QString path);
#endif

/// A `popup` message: open `channelName` in a popup, or embed it into the
/// native window `parentWindowId`.
struct PopupRequest {
    QString channelName;
    std::optional<unsigned long long> parentWindowId;
    /// Where to put the embedded split, in the parent's client coordinates.
    std::optional<QRect> bounds;

    bool operator==(const PopupRequest &) const = default;
};

/// Returns nullopt if the message is invalid.
std::optional<PopupRequest> parsePopupRequest(const QJsonObject &root);

/// Parses a native window id given as a decimal string or a number.
std::optional<unsigned long long> parseWindowId(const QJsonValue &value);

}  // namespace chatterino::nm::detail

namespace chatterino {

class Application;
class Paths;
class Channel;
class Modes;

using ChannelPtr = std::shared_ptr<Channel>;

void registerNmHost(Modes modes, const Paths &paths);
ExpectedStr<void> registerNmHost(const Paths &paths);
std::string &getNmQueueName(const Paths &paths);

Atomic<std::optional<QString>> &nmIpcError();

namespace nm::client {

void sendMessage(const QByteArray &array);
void writeToCout(const QByteArray &array);

}  // namespace nm::client

class NativeMessagingServer final
{
public:
    NativeMessagingServer();
    NativeMessagingServer(const NativeMessagingServer &) = delete;
    NativeMessagingServer(NativeMessagingServer &&) = delete;
    NativeMessagingServer &operator=(const NativeMessagingServer &) = delete;
    NativeMessagingServer &operator=(NativeMessagingServer &&) = delete;
    ~NativeMessagingServer();

    void start();

private:
    class ReceiverThread : public QThread
    {
    public:
        ReceiverThread(NativeMessagingServer &parent);

        void run() override;

    private:
        void handleMessage(const QJsonObject &root);
        void handleSelect(const QJsonObject &root);
        void handleDetach(const QJsonObject &root);
        void handleSync(const QJsonObject &root);
        void handlePopup(const QJsonObject &root);
        void handleClosePopup(const QJsonObject &root);

        NativeMessagingServer &parent_;
    };

    void syncChannels(const QJsonArray &twitchChannels);

    ReceiverThread *thread;

    /// This vector contains all channels that are open the user's browser.
    /// These channels are joined to be able to switch channels more quickly.
    std::vector<ChannelPtr> channelWarmer_;

    friend ReceiverThread;
};

enum class BrowserManifestFormat {
    Chrome,
    Firefox,
};

}  // namespace chatterino
