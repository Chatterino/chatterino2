// SPDX-FileCopyrightText: 2023 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#include "controllers/commands/builtin/chatterino/Debugging.hpp"

#include "Application.hpp"
#include "common/Channel.hpp"
#include "common/Env.hpp"
#include "controllers/commands/CommandContext.hpp"
#include "controllers/notifications/NotificationController.hpp"
#include "controllers/plugins/PluginController.hpp"
#include "controllers/plugins/PluginRepository.hpp"
#include "controllers/spellcheck/SpellChecker.hpp"
#include "messages/Image.hpp"
#include "messages/Message.hpp"
#include "messages/MessageBuilder.hpp"
#include "messages/MessageElement.hpp"
#include "providers/twitch/eventsub/Controller.hpp"
#include "providers/twitch/TwitchChannel.hpp"
#include "providers/twitch/TwitchIrcServer.hpp"
#include "singletons/FileLogger.hpp"
#include "singletons/Settings.hpp"
#include "singletons/Theme.hpp"
#include "singletons/Toasts.hpp"
#include "singletons/Updates.hpp"
#include "singletons/WindowManager.hpp"
#include "util/PostToThread.hpp"

#include <QApplication>
#include <QLoggingCategory>
#include <QProcess>
#include <QProcessEnvironment>
#include <QString>

using namespace Qt::StringLiterals;

namespace {

bool restartChatterino(const QProcessEnvironment &env)
{
    chatterino::getSettings()->requestSave();

    QProcess proc;
    proc.setProgram(qApp->applicationFilePath());
    // https://doc.qt.io/qt-6/debug.html#environment-variables-recognized-by-qt
    proc.setProcessEnvironment(env);
    if (proc.startDetached())
    {
        chatterino::getSettings()
            ->disableSave();  // only disable if the process started
        QMetaObject::invokeMethod(
            qApp,
            [] {
                QApplication::exit();
            },
            Qt::QueuedConnection);
        return true;
    }

    return false;
}

QString dequoteFilePath(QString filePath)
{
    if (filePath.startsWith('"') && filePath.endsWith('"') &&
        filePath.length() > 2)
    {
        return filePath.mid(1, filePath.length() - 2);
    }
    return filePath;
}

QProcessEnvironment setUpEnvironmentForLogging(const QStringList &loggingRules)
{
    static constexpr QLatin1String loggingRulesEnv("QT_LOGGING_RULES");

    auto env = QProcessEnvironment::systemEnvironment();
    if (!loggingRules.isEmpty())
    {
        env.insert(loggingRulesEnv, loggingRules.join(';'));
    }
    else if (!env.contains(loggingRulesEnv))
    {
        // by default, enable all debug logging
        env.insert(loggingRulesEnv, "chatterino.*.debug=true");
    }

    return env;
}

}  // namespace

namespace chatterino::commands {

QString setLoggingRules(const CommandContext &ctx)
{
    if (ctx.words.size() < 2)
    {
        ctx.channel->addSystemMessage(
            "Usage: /c2-set-logging-rules <rules...>. To enable debug logging "
            "for all categories from Chatterino, use "
            "'chatterino.*.debug=true'. For the format on the rules, see "
            "https://doc.qt.io/qt-6/"
            "qloggingcategory.html#configuring-categories");
        return {};
    }

    auto filterRules = ctx.words.mid(1).join('\n');

    QLoggingCategory::setFilterRules(filterRules);

    auto message =
        QStringLiteral("Updated filter rules to '%1'.").arg(filterRules);

    if (!qgetenv("QT_LOGGING_RULES").isEmpty())
    {
        message += QStringLiteral(
            " Warning: Logging rules were previously set by the "
            "QT_LOGGING_RULES environment variable. This might cause "
            "interference - see: "
            "https://doc.qt.io/qt-6/qloggingcategory.html#setFilterRules");
    }

    ctx.channel->addSystemMessage(message);
    return {};
}

QString toggleThemeReload(const CommandContext &ctx)
{
    if (getTheme()->isAutoReloading())
    {
        getTheme()->setAutoReload(false);
        ctx.channel->addSystemMessage(u"Disabled theme auto reloading."_s);
        return {};
    }

    getTheme()->setAutoReload(true);
    ctx.channel->addSystemMessage(u"Auto reloading theme every %1 ms."_s.arg(
        Theme::AUTO_RELOAD_INTERVAL_MS));
    return {};
}

QString listEnvironmentVariables(const CommandContext &ctx)
{
    const auto &channel = ctx.channel;
    if (channel == nullptr)
    {
        return "";
    }

    auto env = Env::get();

    QStringList debugMessages{
        "recentMessagesApiUrl: " + env.recentMessagesApiUrl,
        "linkResolverUrl: " + env.linkResolverUrl,
        "proxyUrl: " + env.proxyUrl.value_or("N/A"),
        "twitchServerHost: " + env.twitchServerHost,
        "twitchServerPort: " + QString::number(env.twitchServerPort),
        "twitchServerSecure: " + QString::number(env.twitchServerSecure),
    };

    for (QString &str : debugMessages)
    {
        MessageBuilder builder;
        builder.emplace<TimestampElement>(QTime::currentTime());
        builder.emplace<TextElement>(str, MessageElementFlag::Text,
                                     MessageColor::System);
        channel->addMessage(builder.release(), MessageContext::Original);
    }
    return "";
}

QString listArgs(const CommandContext &ctx)
{
    const auto &channel = ctx.channel;
    if (channel == nullptr)
    {
        return "";
    }

    QString msg = QApplication::instance()->arguments().join(' ');

    channel->addSystemMessage(msg);

    return "";
}

QString forceImageGarbageCollection(const CommandContext &ctx)
{
    (void)ctx;

    runInGuiThread([] {
        auto &iep = ImageExpirationPool::instance();
        iep.freeOld();
    });
    return "";
}

QString forceImageUnload(const CommandContext &ctx)
{
    (void)ctx;

    runInGuiThread([] {
        auto &iep = ImageExpirationPool::instance();
        iep.freeAll();
    });
    return "";
}

QString forceLayoutChannelViews(const CommandContext & /*ctx*/)
{
    getApp()->getWindows()->forceLayoutChannelViews();
    return {};
}

QString incrementImageGeneration(const CommandContext & /*ctx*/)
{
    getApp()->getWindows()->incGeneration();
    return {};
}

QString invalidateBuffers(const CommandContext & /*ctx*/)
{
    getApp()->getWindows()->invalidateChannelViewBuffers();
    return {};
}

QString eventsub(const CommandContext & /*ctx*/)
{
    getApp()->getEventSub()->debug();
    return {};
}

QString debugTest(const CommandContext &ctx)
{
    if (!ctx.channel)
    {
        return "";
    }

    const auto command = ctx.words.value(1);

    if (command == "timeout-irc")
    {
        auto nowMillis = QDateTime::currentDateTime().toSecsSinceEpoch();

        const auto ircText =
            QString(
                "@tmi-sent-ts=%1;room-id=117166826;user-id=11148817;badges=;"
                "badge-info=;flags=;user-type=;emotes=;target-user-id=11148817;"
                "ban-"
                "duration=1 :tmi.twitch.tv CLEARCHAT #testaccount_420 pajlada")
                .arg(nowMillis);
        getApp()->getTwitch()->addFakeMessage(ircText);
    }
    else if (command == "desktop-notify")
    {
        auto title = ctx.twitchChannel->accessStreamStatus()->title;

        getApp()->getToasts()->sendChannelNotification(
            ctx.twitchChannel->getName(), title);
        ctx.channel->addSystemMessage(
            QString("debug-test sent desktop notification"));
    }
    else if (command == "update-check")
    {
        getApp()->getUpdates().checkForUpdates();
        ctx.channel->addSystemMessage(QString("checking for updates"));
    }
    else if (command == "save-settings")
    {
        ctx.channel->addSystemMessage(u"requesting settings save"_s);
        auto res = getSettings()->requestSave();
        switch (res)
        {
            case pajlada::Settings::SettingManager::SaveResult::Failed:
                ctx.channel->addSystemMessage(u"setting save failed"_s);
                break;
            case pajlada::Settings::SettingManager::SaveResult::Success:
                ctx.channel->addSystemMessage(u"setting save success"_s);
                break;
            case pajlada::Settings::SettingManager::SaveResult::Skipped:
                ctx.channel->addSystemMessage(u"setting save skipped"_s);
                break;
        }
    }
    else if (command == "set-watching")
    {
        if (ctx.words.size() < 3)
        {
            ctx.channel->addSystemMessage("Missing name");
            return {};
        }
        auto chan = getApp()->getTwitch()->getOrAddChannel(ctx.words.at(2));
        if (chan != getApp()->getTwitch()->getWatchingChannel().get())
        {
            getApp()->getTwitch()->setWatchingChannel(chan);
        }
    }
    else
    {
        ctx.channel->addSystemMessage(
            QString("debug-test called with command: '%1'").arg(command));
    }

    return "";
}

#ifdef Q_OS_WIN
QString relaunchWithConsole(const CommandContext &ctx)
{
    if (!ctx.channel)
    {
        return {};
    }

    const QString winDebugConsoleEnv = u"QT_WIN_DEBUG_CONSOLE"_s;
    auto env = setUpEnvironmentForLogging(ctx.words.mid(1));
    env.insert(winDebugConsoleEnv, "new");

    bool success = restartChatterino(env);
    if (!success)
    {
        ctx.channel->addSystemMessage("Failed to start process.");
    }

    return {};
}
#endif

QString disableLogfile(const CommandContext &ctx)
{
    FileLogger::instance().disable();

    ctx.channel->addSystemMessage("Logging to file disabled");

    return {};
}

QString enableLogfile(const CommandContext &ctx)
{
    if (!ctx.channel)
    {
        return {};
    }

    if (ctx.words.size() < 2)
    {
        ctx.channel->addSystemMessage(
            "Usage: /debug-enable-logfile <path-to-logfile>");

        return {};
    }

    QString logFilePath = dequoteFilePath(ctx.words.mid(1).join(" "));
    auto result = FileLogger::instance().enable(logFilePath);
    if (result.has_value())
    {
        ctx.channel->addSystemMessage("Logging to file enabled");
    }
    else
    {
        auto error = result.error();

        MessageBuilder builder;
        builder.emplace<TextElement>(
            QString("Unable to open log file '%1'. Error reported by "
                    "the system was: %2 (Hint: Do not quote the file path "
                    "even if it contains spaces)")
                .arg(error.absFilePath, error.errorDesc),
            MessageElementFlags{MessageElementFlag::Text,
                                MessageElementFlag::AlwaysShow},
            MessageColor{QColor(230, 30, 30)});
        ctx.channel->addMessage(builder.release(), MessageContext::Original);
    }

    return {};
}

QString relaunchWithLogfile(const CommandContext &ctx)
{
    if (!ctx.channel)
    {
        return {};
    }

    if (ctx.words.size() < 2)
    {
        ctx.channel->addSystemMessage(
            "Usage: /debug-relaunch-with-logfile <path-to-logfile>");

        return {};
    }

    auto env = setUpEnvironmentForLogging({});
    QString logFilePath = ctx.words.mid(1).join(" ");
    env.insert(env::LOG_TO_FILE, logFilePath);

    bool success = restartChatterino(env);
    if (!success)
    {
        ctx.channel->addSystemMessage("Failed to start process.");
    }

    return {};
}

#ifdef CHATTERINO_HAVE_PLUGINS
QString debugPlugin(const CommandContext &ctx)
{
    if (!ctx.channel)
    {
        return {};
    }
    auto weakChan = ctx.channel->weak_from_this();

    // Send a message in the channel.
    // Multiple lines will be sent as multiple messages (not spaces).
    const auto reply = [weakChan](const QString &raw) {
        auto chan = weakChan.lock();
        QStringView text = QStringView(raw).trimmed();
        if (!chan || text.isEmpty())
        {
            return;
        }
        for (auto line : text.tokenize(u'\n'))
        {
            chan->addSystemMessage(line.toString());
        }
    };

    // Load the repository at `url` and invoke `cb` once loaded.
    const auto loadRepository = [](const QString &url, auto &&cb) {
        auto repo = std::make_shared<PluginRepository>(url);
        // We're creating a cyclic reference here.
        std::ignore = repo->onLoaded.connect([cb, repo] mutable {
            cb(repo);
            // Clear the repository reference after we're done.
            // We need to wait until this signal callback is done, so do it in the next iteration.
            QMetaObject::invokeMethod(qApp, [ref = std::move(repo)] mutable {
                ref = {};
            });
        });
        repo->load();
    };

    if (ctx.words.size() < 2)
    {
        reply("Missing subcommand");
        return {};
    }
    auto subcommand = ctx.words.at(1);
    if (subcommand == u"list")
    {
        for (const auto &url : getSettings()->remotePluginURLs.getValue())
        {
            loadRepository(
                url, [reply](const std::shared_ptr<PluginRepository> &repo) {
                    reply(repo->createSummary());
                });
        }
    }
    else if (subcommand == u"install" || subcommand == u"update")
    {
        if (ctx.words.size() < 3)
        {
            reply("Missing plugin ID");
            return {};
        }
        auto id = ctx.words.at(2);

        bool isUpdate = subcommand == u"update";
        auto installIt = [reply, isUpdate](const RemotePluginPtr &plugin) {
            getApp()->getPlugins()->download({
                .remotePlugin = plugin,
                .onExistingOverwrite =
                    [reply] {
                        reply("Plugin is already installed - overwriting it.");
                        return true;
                    },
                .onDone =
                    [reply, isUpdate](const auto &result) {
                        auto term = isUpdate ? u"update"_s : u"install"_s;
                        if (result)
                        {
                            reply(u"Successfully " % term % u"ed plugin.");
                        }
                        else
                        {
                            reply(u"Failed to " % term % " plugin: " %
                                  result.error());
                        }
                    },
                .update = isUpdate,
            });
        };

        std::shared_ptr<bool> foundID(new bool(false),
                                      [reply](const bool *ptr) {
                                          if (!*ptr)
                                          {
                                              reply("Failed to find plugin.");
                                          }
                                          delete ptr;
                                      });
        for (const auto &url : getSettings()->remotePluginURLs.getValue())
        {
            loadRepository(url,
                           [id, foundID, installIt](
                               const std::shared_ptr<PluginRepository> &repo) {
                               if (*foundID)
                               {
                                   return;
                               }
                               for (const auto &plugin : repo->getPlugins())
                               {
                                   if (plugin->id == id)
                                   {
                                       *foundID = true;
                                       installIt(plugin);
                                       break;
                                   }
                               }
                           });
        }
    }
    else if (subcommand == u"uninstall" || subcommand == u"remove")
    {
        if (ctx.words.size() < 3)
        {
            reply("Missing plugin ID");
            return {};
        }
        auto id = ctx.words.at(2);
        auto res = getApp()->getPlugins()->removePlugin(
            id, {
                    .eraseData = ctx.words.contains(u"--erase-data"_s),
                });
        if (res)
        {
            reply("Removed " % id);
        }
        else
        {
            reply("Failed to remove plugin: " % res.error());
        }
    }
    else
    {
        reply(u"Unknown subcommand: '" % subcommand % "'");
    }
    return {};
}
#endif

}  // namespace chatterino::commands
