// SPDX-FileCopyrightText: 2018 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#include "singletons/NativeMessaging.hpp"

#include "Application.hpp"
#include "common/Literals.hpp"
#include "common/Modes.hpp"
#include "common/QLogging.hpp"
#include "debug/AssertInGuiThread.hpp"
#include "providers/twitch/TwitchIrcServer.hpp"
#include "singletons/Paths.hpp"
#include "singletons/Settings.hpp"
#include "singletons/WindowManager.hpp"
#include "util/IpcQueue.hpp"
#include "util/PostToThread.hpp"
#include "util/Twitch.hpp"
#include "util/XDGDirectory.hpp"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QSettings>
#include <QStringBuilder>

#include <cmath>
#include <iostream>

#ifdef Q_OS_WIN
#    include "widgets/AttachedWindow.hpp"
#endif

namespace {

using namespace chatterino::nm::detail;
using namespace chatterino;
using namespace chatterino::literals;

const QString EXTENSION_ID = u"glknmaideaikkmemifbfkhnomoknepka"_s;
constexpr const size_t MESSAGE_SIZE = 1024;

struct Config {
#ifdef Q_OS_WIN
    QString fileName;
    QString registryKey;
#else
    QString browserDirectory;
    QString nmDirectory;
#endif
};

const Config FIREFOX{
#ifdef Q_OS_WIN
    .fileName = u"native-messaging-manifest-firefox.json"_s,
    .registryKey =
        u"HKCU\\Software\\Mozilla\\NativeMessagingHosts\\com.chatterino.chatterino"_s,
#elif defined(Q_OS_MACOS)
    .browserDirectory = u"~/Library/Application Support/Mozilla"_s,
    .nmDirectory = u"NativeMessagingHosts"_s,
#else
    .browserDirectory = u"~/.mozilla"_s,
    .nmDirectory = u"native-messaging-hosts"_s,
#endif
};

const Config CHROME{
#ifdef Q_OS_WIN
    .fileName = u"native-messaging-manifest-chrome.json"_s,
    .registryKey =
        u"HKCU\\Software\\Google\\Chrome\\NativeMessagingHosts\\com.chatterino.chatterino"_s,
#elif defined(Q_OS_MACOS)
    .browserDirectory = u"~/Library/Application Support/Google/Chrome/"_s,
    .nmDirectory = u"NativeMessagingHosts"_s,
#else
    .browserDirectory = u"~/.config/google-chrome"_s,
    .nmDirectory = u"NativeMessagingHosts"_s,
#endif
};

// Edge is Chromium-based and uses the same native messaging manifest format
// as Chrome. The registration path below is Windows-specific.
#ifdef Q_OS_WIN
const Config EDGE{
    .fileName = u"native-messaging-manifest-edge.json"_s,
    .registryKey =
        u"HKCU\\Software\\Microsoft\\Edge\\NativeMessagingHosts\\com.chatterino.chatterino"_s,
};
#endif

ExpectedStr<void> registerNmManifest([[maybe_unused]] const Paths &paths,
                                     const Config &config,
                                     const QJsonDocument &document)
{
#ifdef Q_OS_WIN
    auto result =
        writeManifestTo(paths.miscDirectory, u"."_s, config.fileName, document);
    if (!result)
    {
        return makeUnexpected(result.error());
    }

    QSettings registry(config.registryKey, QSettings::NativeFormat);
    registry.setValue("Default",
                      QString(paths.miscDirectory % u'/' % config.fileName));
    registry.sync();
    if (registry.status() != QSettings::NoError)
    {
        return makeUnexpected(
            QString(u"Failed to register native messaging host in "_s %
                    config.registryKey));
    }
#else
    return writeManifestTo(config.browserDirectory, config.nmDirectory,
                           u"com.chatterino.chatterino.json"_s, document);
#endif
    return {};
}

QJsonObject buildBaseDocument()
{
    return QJsonObject{
        {u"name"_s, "com.chatterino.chatterino"_L1},
        {u"description"_s, "Browser interaction with chatterino."_L1},
        {u"path"_s, QCoreApplication::applicationFilePath()},
        {u"type"_s, "stdio"_L1},
    };
}

QJsonDocument buildChromeManifest(const QStringList &extensionIDs)
{
    auto obj = buildBaseDocument();
    QJsonArray allowedOriginsArr = {
        u"chrome-extension://%1/"_s.arg(EXTENSION_ID)};

    for (const auto &id : extensionIDs)
    {
        QString trimmedID = id.trimmed();
        if (!trimmedID.isEmpty())
        {
            allowedOriginsArr.append(
                u"chrome-extension://%1/"_s.arg(trimmedID));
        }
    }

    obj.insert("allowed_origins", allowedOriginsArr);

    return QJsonDocument{obj};
}

QJsonDocument buildFirefoxManifest(const QStringList &extensionIDs)
{
    auto obj = buildBaseDocument();
    QJsonArray allowedExtensions = {"chatterino_native@chatterino.com"};

    for (const auto &id : extensionIDs)
    {
        QString trimmedID = id.trimmed();
        if (!trimmedID.isEmpty())
        {
            allowedExtensions.append(trimmedID);
        }
    }

    obj.insert("allowed_extensions", allowedExtensions);

    return QJsonDocument{obj};
}

#ifndef Q_OS_WIN
void writeManifestToCustomPath(const QJsonDocument &manifest)
{
    auto customPath = parseCustomPath(
        getSettings()->customNativeMessagingManifestPath.getValue());
    if (!customPath.has_value())
    {
        return;
    }

    QFile file(customPath.value());
    if (!file.open(QFile::WriteOnly | QFile::Truncate))
    {
        qCWarning(chatterinoNativeMessage)
            << "Failed to open" << customPath.value();
    }
    else
    {
        file.write(manifest.toJson());
    }
}
#endif

}  // namespace

namespace chatterino::nm::detail {

ExpectedStr<void> writeManifestTo(QString directory, const QString &nmDirectory,
                                  const QString &filename,
                                  const QJsonDocument &json)
{
    if (directory.startsWith('~'))
    {
        directory = QDir::homePath() % QStringView{directory}.sliced(1);
    }

    QDir dir(directory);
    if (!dir.exists(nmDirectory) && !dir.mkdir(nmDirectory))
    {
        return makeUnexpected(
            QString(u"Failed to create " % nmDirectory % u" in " % directory));
    }
    dir.cd(nmDirectory);

    QFile file(dir.filePath(filename));
    if (!file.open(QFile::WriteOnly | QFile::Truncate))
    {
        return makeUnexpected(
            QString(u"Failed to open " % filename % u" in " % directory));
    }
    const auto data = json.toJson();
    if (file.write(data) != data.size() || !file.flush())
    {
        return makeUnexpected(
            QString(u"Failed to write " % filename % u" in " % directory));
    }

    return {};
}

#ifndef Q_OS_WIN
std::optional<QString> parseCustomPath(QString path)
{
    if (path.isEmpty())
    {
        return {};
    }

#    ifdef Q_OS_LINUX
    path = path.replace("$XDG_CONFIG_HOME",
                        getXDGUserDirectories(XDGDirectoryType::Config).at(0))
               .replace("$XDG_DATA_HOME",
                        getXDGUserDirectories(XDGDirectoryType::Data).at(0));
#    endif

    if (path.startsWith('~'))
    {
        path = QDir::homePath() % QStringView{path}.sliced(1);
    }

    if (!path.startsWith('/'))
    {
        return {};
    }

    return path;
}
#endif

std::optional<PopupRequest> parsePopupRequest(const QJsonObject &root)
{
    if (root["type"_L1].toString() != u"twitch"_s)
    {
        return std::nullopt;
    }

    PopupRequest request{
        .channelName = root["name"_L1].toString(),
        .parentWindowId = std::nullopt,
        .bounds = std::nullopt,
    };
    // The name ends up in raw IRC commands, so it must be a plain login.
    auto match = twitchUserNameRegexp().match(request.channelName);
    if (!match.hasMatch() ||
        match.capturedLength() != request.channelName.length())
    {
        return std::nullopt;
    }

    if (root.contains("parentWindowId"_L1))
    {
        request.parentWindowId = parseWindowId(root["parentWindowId"_L1]);
        if (!request.parentWindowId)
        {
            return std::nullopt;
        }
    }

    if (root.contains("bounds"_L1))
    {
        auto bounds = root["bounds"_L1].toObject();
        QRect rect(bounds["x"_L1].toInt(), bounds["y"_L1].toInt(),
                   bounds["width"_L1].toInt(), bounds["height"_L1].toInt());
        if (rect.width() <= 0 || rect.height() <= 0)
        {
            return std::nullopt;
        }
        request.bounds = rect;
    }

    return request;
}

std::optional<unsigned long long> parseWindowId(const QJsonValue &value)
{
    unsigned long long id{};
    if (value.isString())
    {
        bool ok{};
        id = value.toString().toULongLong(&ok);
        if (!ok)
        {
            return std::nullopt;
        }
    }
    else if (value.isDouble())
    {
        // JSON numbers are doubles, which hold integers exactly up to 2^53.
        auto number = value.toDouble();
        if (number < 0 || number > 9007199254740992.0 ||
            number != std::floor(number))
        {
            return std::nullopt;
        }
        id = static_cast<unsigned long long>(number);
    }

    if (id == 0)
    {
        return std::nullopt;
    }
    return id;
}

}  // namespace chatterino::nm::detail

namespace chatterino {

using namespace chatterino::nm::detail;
using namespace literals;

ExpectedStr<void> registerNmHost(const Paths &paths)
{
    QStringList extensionIDs =
        getSettings()->additionalExtensionIDs.getValue().split(
            ';', Qt::SkipEmptyParts);

    QJsonDocument chromeManifest = buildChromeManifest(extensionIDs);
    QJsonDocument firefoxManifest = buildFirefoxManifest(extensionIDs);

    QStringList errors;

    const auto chromeRegistered =
        registerNmManifest(paths, CHROME, chromeManifest);
    if (!chromeRegistered)
    {
        qCDebug(chatterinoNativeMessage)
            << "Chrome native messaging registration:"
            << chromeRegistered.error();
        errors.append(u"Chrome: "_s % chromeRegistered.error());
    }
    const auto firefoxRegistered =
        registerNmManifest(paths, FIREFOX, firefoxManifest);
    if (!firefoxRegistered)
    {
        qCDebug(chatterinoNativeMessage)
            << "Firefox native messaging registration:"
            << firefoxRegistered.error();
        errors.append(u"Firefox: "_s % firefoxRegistered.error());
    }

#ifdef Q_OS_WIN
    const auto edgeRegistered = registerNmManifest(paths, EDGE, chromeManifest);
    if (!edgeRegistered)
    {
        qCDebug(chatterinoNativeMessage)
            << "Edge native messaging registration:" << edgeRegistered.error();
        errors.append(u"Edge: "_s % edgeRegistered.error());
    }
#endif

#ifndef Q_OS_WIN
    switch (getSettings()->customNativeMessagingManifestFormat.getEnum())
    {
        case BrowserManifestFormat::Chrome:
            writeManifestToCustomPath(chromeManifest);
            break;
        case BrowserManifestFormat::Firefox:
            writeManifestToCustomPath(firefoxManifest);
            break;
    }
#endif
    if (!errors.isEmpty())
    {
        return makeUnexpected(errors.join('\n'));
    }
    return {};
}

void registerNmHost(Modes modes, const Paths &paths)
{
    if (modes.isPortable)
    {
        return;
    }

    std::ignore = registerNmHost(paths);
}

std::string &getNmQueueName(const Paths &paths)
{
    static std::string name =
        "chatterino_gui" + paths.applicationFilePathHash.toStdString();
    return name;
}

// CLIENT

namespace nm::client {

void sendMessage(const QByteArray &array)
{
    ipc::sendMessage("chatterino_gui", array);
}

void writeToCout(const QByteArray &array)
{
    const auto *data = array.data();
    auto size = uint32_t(array.size());

    // We're writing the raw bytes to cout.
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
    std::cout.write(reinterpret_cast<char *>(&size), 4);
    std::cout.write(data, size);
    std::cout.flush();
}

}  // namespace nm::client

// SERVER
NativeMessagingServer::NativeMessagingServer()
    : thread(new ReceiverThread(*this))
{
    this->thread->setObjectName("C2NMReceiver");
}

NativeMessagingServer::~NativeMessagingServer()
{
    if (!ipc::IpcQueue::remove("chatterino_gui"))
    {
        qCWarning(chatterinoNativeMessage) << "Failed to remove message queue";
    }
    this->thread->requestInterruption();
    this->thread->quit();
    // Most likely, the receiver thread will still wait for a message
    if (!this->thread->wait(100))
    {
        this->thread->terminate();

        if (!this->thread->wait(100))
        {
            qCWarning(chatterinoNativeMessage)
                << "Failed to terminate thread cleanly";
        }
    }
}

void NativeMessagingServer::start()
{
    this->thread->start();
}

NativeMessagingServer::ReceiverThread::ReceiverThread(
    NativeMessagingServer &parent)
    : parent_(parent)
{
}

void NativeMessagingServer::ReceiverThread::run()
{
    auto [messageQueue, error] =
        ipc::IpcQueue::tryReplaceOrCreate("chatterino_gui", 100, MESSAGE_SIZE);

    if (!error.isEmpty())
    {
        qCDebug(chatterinoNativeMessage)
            << "Failed to create message queue:" << error;

        nmIpcError().set(error);
        return;
    }

    while (!this->isInterruptionRequested())
    {
        auto buf = messageQueue->receive();
        if (buf.isEmpty())
        {
            continue;
        }
        auto document = QJsonDocument::fromJson(buf);

        this->handleMessage(document.object());
    }
}

void NativeMessagingServer::ReceiverThread::handleMessage(
    const QJsonObject &root)
{
    QString action = root["action"_L1].toString();

    if (action == "select")
    {
        this->handleSelect(root);
        return;
    }
    if (action == "detach")
    {
        this->handleDetach(root);
        return;
    }
    if (action == "sync")
    {
        this->handleSync(root);
        return;
    }
    if (action == "popup")
    {
        this->handlePopup(root);
        return;
    }
    if (action == "close-popup")
    {
        this->handleClosePopup(root);
        return;
    }

    qCDebug(chatterinoNativeMessage) << "NM unknown action" << action;
}

// NOLINTBEGIN(readability-convert-member-functions-to-static)
void NativeMessagingServer::ReceiverThread::handleSelect(
    const QJsonObject &root)
{
    QString type = root["type"_L1].toString();
    bool attach = root["attach"_L1].toBool();
    bool attachFullscreen = root["attach_fullscreen"_L1].toBool();
    QString name = root["name"_L1].toString();

#ifdef USEWINSDK
    const auto sizeObject = root["size"_L1].toObject();
    AttachedWindow::GetArgs args = {
        .winId = root["winId"_L1].toString(),
        .yOffset = root["yOffset"_L1].toInt(-1),
        .x = sizeObject["x"_L1].toDouble(-1.0),
        .pixelRatio = sizeObject["pixelRatio"_L1].toDouble(-1.0),
        .width = sizeObject["width"_L1].toInt(-1),
        .height = sizeObject["height"_L1].toInt(-1),
        .fullscreen = attachFullscreen,
    };

    qCDebug(chatterinoNativeMessage)
        << args.x << args.pixelRatio << args.width << args.height << args.winId;

    if (args.winId.isNull())
    {
        qCDebug(chatterinoNativeMessage) << "winId in select is missing";
        return;
    }
#endif

    if (type != u"twitch"_s)
    {
        qCDebug(chatterinoNativeMessage) << "NM unknown channel type";
        return;
    }

    postToThread([=] {
        if (!name.isEmpty())
        {
            auto channel = getApp()->getTwitch()->getOrAddChannel(name);
            if (getApp()->getTwitch()->getWatchingChannel().get() != channel)
            {
                getApp()->getTwitch()->setWatchingChannel(channel);
            }
        }

        if (attach || attachFullscreen)
        {
#ifdef USEWINSDK
            auto *window = AttachedWindow::getForeground(args);
            if (!name.isEmpty())
            {
                window->setChannel(
                    getApp()->getTwitch()->getOrAddChannel(name));
            }
#endif
        }
    });
}

void NativeMessagingServer::ReceiverThread::handleDetach(
    const QJsonObject &root)
{
    QString winId = root["winId"_L1].toString();

    if (winId.isNull())
    {
        qCDebug(chatterinoNativeMessage) << "NM winId missing";
        return;
    }

#ifdef USEWINSDK
    postToThread([winId] {
        qCDebug(chatterinoNativeMessage) << "NW detach";
        AttachedWindow::detach(winId);
    });
#endif
}
// NOLINTEND(readability-convert-member-functions-to-static)

void NativeMessagingServer::ReceiverThread::handleSync(const QJsonObject &root)
{
    // Structure:
    // { action: 'sync', twitchChannels?: string[] }
    postToThread([&parent = this->parent_,
                  twitch = root["twitchChannels"_L1].toArray()] {
        parent.syncChannels(twitch);
    });
}

// NOLINTBEGIN(readability-convert-member-functions-to-static)
void NativeMessagingServer::ReceiverThread::handlePopup(const QJsonObject &root)
{
    // Structure:
    // { action: 'popup', type: 'twitch', name: string,
    //   parentWindowId?: string | number,
    //   bounds?: { x: number, y: number, width: number, height: number } }
    auto request = parsePopupRequest(root);
    if (!request)
    {
        qCDebug(chatterinoNativeMessage) << "NM invalid popup";
        return;
    }

#ifndef USEWINSDK
    if (request->parentWindowId)
    {
        qCDebug(chatterinoNativeMessage)
            << "NM embedding a popup is only supported on Windows";
        return;
    }
#endif

    postToThread([request = *std::move(request)] {
        auto channel =
            getApp()->getTwitch()->getOrAddChannel(request.channelName);
        if (request.parentWindowId)
        {
            getApp()->getWindows()->embedSplit(*request.parentWindowId, channel,
                                               request.bounds);
        }
        else
        {
            getApp()->getWindows()->openInPopup(channel);
        }
    });
}

void NativeMessagingServer::ReceiverThread::handleClosePopup(
    const QJsonObject &root)
{
    // Structure:
    // { action: 'close-popup', parentWindowId: string | number }
    auto parentWindowId = parseWindowId(root["parentWindowId"_L1]);
    if (!parentWindowId)
    {
        qCDebug(chatterinoNativeMessage) << "NM parentWindowId missing";
        return;
    }

    postToThread([parentWindowId = *parentWindowId] {
        getApp()->getWindows()->closeEmbeddedSplit(parentWindowId);
    });
}
// NOLINTEND(readability-convert-member-functions-to-static)

void NativeMessagingServer::syncChannels(const QJsonArray &twitchChannels)
{
    assertInGuiThread();

    std::vector<ChannelPtr> updated;
    updated.reserve(twitchChannels.size());
    for (const auto value : twitchChannels)
    {
        auto name = value.toString();
        if (name.isEmpty())
        {
            continue;
        }
        // the deduping is done on the extension side
        updated.emplace_back(getApp()->getTwitch()->getOrAddChannel(name));
    }

    // This will destroy channels that aren't used anymore.
    this->channelWarmer_ = std::move(updated);
}

Atomic<std::optional<QString>> &nmIpcError()
{
    static Atomic<std::optional<QString>> x;
    return x;
}

}  // namespace chatterino
