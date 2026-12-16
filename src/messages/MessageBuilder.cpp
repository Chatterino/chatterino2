// SPDX-FileCopyrightText: 2017 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#include "messages/MessageBuilder.hpp"

#include "Application.hpp"
#include "common/LinkParser.hpp"
#include "common/Literals.hpp"
#include "common/QLogging.hpp"
#include "controllers/accounts/AccountController.hpp"
#include "controllers/emotes/EmoteController.hpp"
#include "controllers/highlights/HighlightController.hpp"
#include "controllers/highlights/HighlightResult.hpp"
#include "controllers/ignores/IgnoreController.hpp"
#include "controllers/ignores/IgnorePhrase.hpp"
#include "controllers/userdata/UserDataController.hpp"
#include "messages/AsciiArt.hpp"
#include "messages/Emote.hpp"
#include "messages/Image.hpp"
#include "messages/Message.hpp"
#include "messages/MessageColor.hpp"
#include "messages/MessageElement.hpp"
#include "messages/MessageThread.hpp"
#include "providers/bttv/BttvBadges.hpp"
#include "providers/bttv/BttvEmotes.hpp"
#include "providers/chatterino/ChatterinoBadges.hpp"
#include "providers/colors/ColorProvider.hpp"
#include "providers/emoji/Emojis.hpp"
#include "providers/ffz/FfzBadges.hpp"
#include "providers/ffz/FfzEmotes.hpp"
#include "providers/links/LinkResolver.hpp"
#include "providers/seventv/SeventvBadges.hpp"
#include "providers/seventv/SeventvEmotes.hpp"
#include "providers/twitch/api/Helix.hpp"
#include "providers/twitch/ChannelPointReward.hpp"
#include "providers/twitch/TwitchAccount.hpp"
#include "providers/twitch/TwitchBadge.hpp"
#include "providers/twitch/TwitchBadges.hpp"
#include "providers/twitch/TwitchChannel.hpp"
#include "providers/twitch/TwitchIrc.hpp"
#include "providers/twitch/TwitchIrcServer.hpp"
#include "providers/twitch/TwitchUsers.hpp"
#include "providers/twitch/UserColor.hpp"
#include "singletons/Resources.hpp"
#include "singletons/Settings.hpp"
#include "singletons/StreamerMode.hpp"
#include "singletons/Theme.hpp"
#include "singletons/WindowManager.hpp"
#include "util/FormatTime.hpp"
#include "util/Helpers.hpp"
#include "util/IrcHelpers.hpp"
#include "util/QStringHash.hpp"
#include "util/Variant.hpp"
#include "widgets/Window.hpp"

#include <QApplication>
#include <QColor>
#include <QDateTime>
#include <QDebug>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QSaveFile>
#include <QStringBuilder>
#include <QTimeZone>

#include <algorithm>
#include <chrono>
#include <unordered_set>

using namespace chatterino::literals;

namespace {

using namespace chatterino;
using namespace std::chrono_literals;

const QColor AUTOMOD_USER_COLOR{"blue"};

const QString regexHelpString("(\\w+)[.,!?;:]*?$");

// matches a mention with punctuation at the end, like "@username," or "@username!!!" where capture group would return "username"
const QRegularExpression mentionRegex("^@" + regexHelpString);

// if findAllUsernames setting is enabled, matches strings like in the examples above, but without @ symbol at the beginning
const QRegularExpression allUsernamesMentionRegex("^" + regexHelpString);

const QRegularExpression SPACE_REGEX("\\s");

constexpr QStringView ANONYMOUS_GIFTER_ID = u"274598607";

struct HypeChatPaidLevel {
    std::chrono::seconds duration;
    uint8_t numeric;
};

const std::unordered_map<QString, HypeChatPaidLevel> HYPE_CHAT_PAID_LEVEL{
    {u"ONE"_s, {30s, 1}},    {u"TWO"_s, {2min + 30s, 2}},
    {u"THREE"_s, {5min, 3}}, {u"FOUR"_s, {10min, 4}},
    {u"FIVE"_s, {30min, 5}}, {u"SIX"_s, {1h, 6}},
    {u"SEVEN"_s, {2h, 7}},   {u"EIGHT"_s, {3h, 8}},
    {u"NINE"_s, {4h, 9}},    {u"TEN"_s, {5h, 10}},
};

struct PinnedMessageBadgeMetadata {
    QColor usernameColor;
    std::vector<TwitchBadge> twitchBadges;
    std::unordered_map<QString, QString> twitchBadgeInfos;
};

constexpr qsizetype PINNED_MESSAGE_BADGE_CACHE_LIMIT = 256;
constexpr QStringView PINNED_MESSAGE_BADGE_CACHE_FILE =
    u"pinned-message-badge-cache.json";

QString pinnedMessageBadgeCacheKey(const TwitchChannel &channel,
                                   const QString &messageID)
{
    return channel.roomId() + ':' + messageID;
}

std::optional<QJsonObject> parsePinnedMessageBadgeCache(const QByteArray &data,
                                                        const QString &source)
{
    if (data.isEmpty())
    {
        return QJsonObject{};
    }

    QJsonParseError error{};
    const auto document = QJsonDocument::fromJson(data, &error);
    if (error.error != QJsonParseError::NoError)
    {
        qCWarning(chatterinoTwitch)
            << "Failed to parse pinned message badge cache from" << source
            << ':' << error.errorString();
        return std::nullopt;
    }
    if (!document.isObject())
    {
        qCWarning(chatterinoTwitch)
            << "Pinned message badge cache from" << source
            << "does not contain a JSON object";
        return std::nullopt;
    }

    return document.object();
}

bool writePinnedMessageBadgeCache(const QJsonObject &cache)
{
    QSaveFile file(getApp()->getPaths().cacheFilePath(
        PINNED_MESSAGE_BADGE_CACHE_FILE.toString()));
    if (!file.open(QIODevice::WriteOnly))
    {
        qCWarning(chatterinoTwitch)
            << "Failed to open pinned message badge cache for writing:"
            << file.errorString();
        return false;
    }

    const auto data = QJsonDocument(cache).toJson(QJsonDocument::Compact);
    if (file.write(data) != data.size())
    {
        qCWarning(chatterinoTwitch)
            << "Failed to write pinned message badge cache:"
            << file.errorString();
        file.cancelWriting();
        return false;
    }
    if (!file.commit())
    {
        qCWarning(chatterinoTwitch)
            << "Failed to save pinned message badge cache:"
            << file.errorString();
        return false;
    }
    return true;
}

std::optional<QJsonObject> pinnedMessageBadgeCache()
{
    const auto cachePath = getApp()->getPaths().cacheFilePath(
        PINNED_MESSAGE_BADGE_CACHE_FILE.toString());
    QFile file(cachePath);
    if (file.exists())
    {
        if (!file.open(QIODevice::ReadOnly))
        {
            qCWarning(chatterinoTwitch)
                << "Failed to open pinned message badge cache:"
                << file.errorString();
            return std::nullopt;
        }

        const auto data = file.readAll();
        if (file.error() != QFileDevice::NoError)
        {
            qCWarning(chatterinoTwitch)
                << "Failed to read pinned message badge cache:"
                << file.errorString();
            return std::nullopt;
        }

        const auto cache = parsePinnedMessageBadgeCache(data, cachePath);
        if (cache &&
            !getSettings()->legacyPinnedMessageBadgeCache.getValue().isEmpty())
        {
            getSettings()->legacyPinnedMessageBadgeCache.setValue(QString{});
        }
        return cache;
    }

    const auto legacyCache =
        getSettings()->legacyPinnedMessageBadgeCache.getValue();
    if (legacyCache.isEmpty())
    {
        return QJsonObject{};
    }

    const auto cache =
        parsePinnedMessageBadgeCache(legacyCache.toUtf8(), u"settings.json"_s);
    if (cache && writePinnedMessageBadgeCache(*cache))
    {
        getSettings()->legacyPinnedMessageBadgeCache.setValue(QString{});
    }
    return cache;
}

std::optional<PinnedMessageBadgeMetadata> loadPinnedMessageBadgeMetadata(
    const TwitchChannel &channel, const QString &messageID)
{
    const auto cache = pinnedMessageBadgeCache();
    if (!cache)
    {
        return std::nullopt;
    }

    const auto entry =
        cache->value(pinnedMessageBadgeCacheKey(channel, messageID)).toObject();
    if (entry.isEmpty())
    {
        return std::nullopt;
    }

    PinnedMessageBadgeMetadata metadata;
    metadata.usernameColor = QColor(entry.value("usernameColor").toString());

    for (const auto &badgeValue : entry.value("twitchBadges").toArray())
    {
        const auto badgeObject = badgeValue.toObject();
        const auto key = badgeObject.value("key").toString();
        const auto value = badgeObject.value("value").toString();
        if (!key.isEmpty() && !value.isEmpty())
        {
            metadata.twitchBadges.emplace_back(key, value);
        }
    }

    const auto badgeInfos = entry.value("twitchBadgeInfos").toObject();
    for (auto it = badgeInfos.begin(); it != badgeInfos.end(); ++it)
    {
        metadata.twitchBadgeInfos.emplace(it.key(), it.value().toString());
    }

    return metadata;
}

void savePinnedMessageBadgeMetadata(const TwitchChannel &channel,
                                    const Message &message)
{
    if (channel.roomId().isEmpty() || message.id.isEmpty())
    {
        return;
    }

    auto cache = pinnedMessageBadgeCache();
    if (!cache)
    {
        return;
    }

    QJsonArray twitchBadges;
    for (const auto &badge : message.twitchBadges)
    {
        twitchBadges.append(QJsonObject{
            {"key", badge.key_},
            {"value", badge.value_},
        });
    }

    QJsonObject badgeInfos;
    for (const auto &[key, value] : message.twitchBadgeInfos)
    {
        badgeInfos.insert(key, value);
    }

    const auto cacheKey = pinnedMessageBadgeCacheKey(channel, message.id);
    cache->insert(
        cacheKey,
        QJsonObject{
            {"cachedAt", QDateTime::currentMSecsSinceEpoch()},
            {"usernameColor", message.usernameColor.isValid()
                                  ? message.usernameColor.name(QColor::HexArgb)
                                  : QString{}},
            {"twitchBadges", twitchBadges},
            {"twitchBadgeInfos", badgeInfos},
        });

    while (cache->size() > PINNED_MESSAGE_BADGE_CACHE_LIMIT)
    {
        auto oldest = cache->begin();
        for (auto it = cache->begin(); it != cache->end(); ++it)
        {
            const auto cachedAt = it.value()
                                      .toObject()
                                      .value("cachedAt")
                                      .toVariant()
                                      .toLongLong();
            const auto oldestCachedAt = oldest.value()
                                            .toObject()
                                            .value("cachedAt")
                                            .toVariant()
                                            .toLongLong();
            if (cachedAt < oldestCachedAt)
            {
                oldest = it;
            }
        }
        cache->erase(oldest);
    }

    if (writePinnedMessageBadgeCache(*cache))
    {
        getSettings()->legacyPinnedMessageBadgeCache.setValue(QString{});
    }
}

/// MessageFlag::Subscription message types
const QSet<QString> SUB_MESSAGE_TYPES{
    "sub",             //
    "subgift",         //
    "resub",           // resub messages
    "submysterygift",  //
};

QString formatUpdatedEmoteList(const QString &platform,
                               const std::vector<QString> &emoteNames,
                               bool isAdd, bool isFirstWord)
{
    QString text = "";
    if (isAdd)
    {
        text += isFirstWord ? "Added" : "added";
    }
    else
    {
        text += isFirstWord ? "Removed" : "removed";
    }

    if (emoteNames.size() == 1)
    {
        text += QString(" %1 emote ").arg(platform);
    }
    else
    {
        text += QString(" %1 %2 emotes ").arg(emoteNames.size()).arg(platform);
    }

    size_t i = 0;
    for (const auto &emoteName : emoteNames)
    {
        i++;
        if (i > 1)
        {
            text += i == emoteNames.size() ? " and " : ", ";
        }
        text += emoteName;
    }

    text += ".";

    return text;
}

void actuallyTriggerHighlights(const QString &channelName, const QUrl &sound,
                               bool windowAlert)
{
    if (getApp()->getStreamerMode()->isEnabled() &&
        getSettings()->streamerModeMuteMentions)
    {
        // We are in streamer mode with muting mention sounds enabled. Do nothing.
        return;
    }

    if (getSettings()->isMutedChannel(channelName))
    {
        // Do nothing. Pings are muted in this channel.
        return;
    }

    const bool hasFocus = (QApplication::focusWidget() != nullptr);
    const bool resolveFocus =
        !hasFocus || getSettings()->highlightAlwaysPlaySound;

    if (!sound.isEmpty() && resolveFocus)
    {
        getApp()->getSound()->play(sound);
    }

    if (windowAlert)
    {
        getApp()->getWindows()->sendAlert();
    }
}

QString stylizeUsername(const QString &username, const Message &message)
{
    const QString &localizedName = message.localizedName;
    bool hasLocalizedName = !localizedName.isEmpty();

    // The full string that will be rendered in the chat widget
    QString usernameText;

    switch (getSettings()->usernameDisplayMode.getValue())
    {
        case UsernameDisplayMode::Username: {
            usernameText = username;
        }
        break;

        case UsernameDisplayMode::LocalizedName: {
            if (hasLocalizedName)
            {
                usernameText = localizedName;
            }
            else
            {
                usernameText = username;
            }
        }
        break;

        default:
        case UsernameDisplayMode::UsernameAndLocalizedName: {
            if (hasLocalizedName)
            {
                usernameText = username + "(" + localizedName + ")";
            }
            else
            {
                usernameText = username;
            }
        }
        break;
    }

    if (auto nicknameText = getSettings()->matchNickname(usernameText))
    {
        usernameText = *nicknameText;
    }

    return usernameText;
}

std::optional<EmotePtr> getTwitchBadge(const TwitchBadge &badge,
                                       const TwitchChannel *twitchChannel)
{
    if (auto channelBadge =
            twitchChannel->twitchBadge(badge.key_, badge.value_))
    {
        return channelBadge;
    }

    if (auto globalBadge =
            getApp()->getTwitchBadges()->badge(badge.key_, badge.value_))
    {
        return globalBadge;
    }

    return std::nullopt;
}

void appendBadges(MessageBuilder *builder,
                  const std::vector<TwitchBadge> &badges,
                  const std::unordered_map<QString, QString> &badgeInfos,
                  const TwitchChannel *twitchChannel)
{
    if (twitchChannel == nullptr)
    {
        return;
    }

    for (const auto &badge : badges)
    {
        auto badgeEmote = getTwitchBadge(badge, twitchChannel);
        if (!badgeEmote)
        {
            continue;
        }
        auto tooltip = (*badgeEmote)->tooltip.string;

        if (badge.key_ == "bits")
        {
            const auto &cheerAmount = badge.value_;
            tooltip = QString("Twitch cheer %0").arg(cheerAmount);
        }
        else if (badge.key_ == "moderator" &&
                 getSettings()->useCustomFfzModeratorBadges)
        {
            if (auto customModBadge = twitchChannel->ffzCustomModBadge())
            {
                builder
                    ->emplace<ModBadgeElement>(
                        *customModBadge,
                        MessageElementFlag::BadgeChannelAuthority)
                    ->setTooltip((*customModBadge)->tooltip.string);
                // early out, since we have to add a custom badge element here
                continue;
            }
        }
        else if (badge.key_ == "vip" && getSettings()->useCustomFfzVipBadges)
        {
            if (auto customVipBadge = twitchChannel->ffzCustomVipBadge())
            {
                builder
                    ->emplace<VipBadgeElement>(
                        *customVipBadge,
                        MessageElementFlag::BadgeChannelAuthority)
                    ->setTooltip((*customVipBadge)->tooltip.string);
                // early out, since we have to add a custom badge element here
                continue;
            }
        }
        else if (badge.flag_ == MessageElementFlag::BadgeSubscription)
        {
            auto badgeInfoIt = badgeInfos.find(badge.key_);
            if (badgeInfoIt != badgeInfos.end())
            {
                // badge.value_ is 4 chars long if user is subbed on higher tier
                // (tier + amount of months with leading zero if less than 100)
                // e.g. 3054 - tier 3 4,5-year sub. 2108 - tier 2 9-year sub
                const auto &subTier =
                    badge.value_.length() > 3 ? badge.value_.at(0) : '1';
                const auto &subMonths = badgeInfoIt->second;
                tooltip +=
                    QString(" (%1%2 months)")
                        .arg(subTier != '1' ? QString("Tier %1, ").arg(subTier)
                                            : "")
                        .arg(subMonths);
            }
        }
        else if (badge.flag_ == MessageElementFlag::BadgePredictions)
        {
            auto badgeInfoIt = badgeInfos.find(badge.key_);
            if (badgeInfoIt != badgeInfos.end())
            {
                auto infoValue = badgeInfoIt->second;
                auto predictionText =
                    parseTagString(infoValue).replace("⸝", ",");
                // Twitch's comma escape. Careful, the first character is RIGHT LOW PARAPHRASE BRACKET or U+2E1D, which just looks like a comma

                tooltip = QString("Predicted %1").arg(predictionText);
            }
        }

        builder->emplace<BadgeElement>(*badgeEmote, badge.flag_)
            ->setTooltip(tooltip);
    }
}

/// Parses the moderator and VIP badges the author has in the source channel
/// of a shared chat message.
std::vector<TwitchBadge> parseSharedChatBadges(Communi::TagsRef tags)
{
    auto badges = parseBadgeTag(tags, "source-badges");
    std::erase_if(badges, [](const auto &badge) {
        return badge.key_ != "moderator" && badge.key_ != "vip" &&
               badge.key_ != "lead_moderator";
    });
    return badges;
}

/// Parses the badges of the author. For shared messages, this includes the
/// moderator and VIP badges from the source channel.
std::vector<TwitchBadge> parseAuthorBadges(Communi::TagsRef tags,
                                           MessageFlags flags)
{
    auto badges = parseBadgeTag(tags);
    if (!flags.has(MessageFlag::SharedMessage))
    {
        return badges;
    }

    auto authorBadges = parseSharedChatBadges(tags);
    for (auto &badge : badges)
    {
        if (std::ranges::find(authorBadges, badge) == authorBadges.end())
        {
            authorBadges.push_back(std::move(badge));
        }
    }
    return authorBadges;
}

std::vector<TwitchBadge> appendSharedChatBadges(
    MessageBuilder *builder, const std::vector<TwitchBadge> &sharedBadges,
    const QString &sharedChannelName, const TwitchChannel *twitchChannel)
{
    auto appendedBadges = std::vector<TwitchBadge>{};
    for (const auto &badge : sharedBadges)
    {
        auto badgeEmote = getTwitchBadge(badge, twitchChannel);
        if (!badgeEmote)
        {
            continue;
        }

        auto tooltip = (*badgeEmote)->tooltip.string;
        if (sharedChannelName != "")
        {
            tooltip = QString("%1 (%2)").arg(tooltip, sharedChannelName);
        }

        builder->emplace<BadgeElement>(*badgeEmote, badge.flag_)
            ->setTooltip(tooltip);
        appendedBadges.push_back(badge);
    }

    return appendedBadges;
}

EmotePtr makeSharedChatBadge(const QString &sourceName,
                             const QString &sourceProfileURL,
                             const QString &sourceLogin)
{
    if (!sourceProfileURL.isEmpty())
    {
        auto [urlBegin, urlEnd] = splitOnce(sourceProfileURL, u"300x300");
        QString url28px = urlBegin % u"28x28" % urlEnd;
        QString url70px = urlBegin % u"70x70" % urlEnd;
        QString url150px = urlBegin % u"150x150" % urlEnd;

        auto badgeLink = [&] {
            if (sourceLogin.isEmpty())
            {
                return Url{"https://link.twitch.tv/SharedChatViewer"};
            }

            return Url{u"https://www.twitch.tv/%1"_s.arg(sourceLogin)};
        }();

        return std::make_shared<Emote>(Emote{
            .name = EmoteName{},
            .images =
                ImageSet{
                    // The images should be displayed like an 18x18 image
                    Image::fromUrl({url28px}, 18.F / 28.F),
                    Image::fromUrl({url70px}, 18.F / 70.F),
                    Image::fromUrl({url150px}, 18.F / 150.F),
                },
            .tooltip =
                Tooltip{"Shared Message" +
                        (sourceName.isEmpty() ? "" : " from " + sourceName)},
            .homePage = badgeLink,
        });
    }

    return std::make_shared<Emote>(Emote{
        .name = EmoteName{},
        .images = ImageSet{Image::fromResourcePixmap(
            getResources().twitch.sharedChat, 0.25)},
        .tooltip = Tooltip{"Shared Message" +
                           (sourceName.isEmpty() ? "" : " from " + sourceName)},
        .homePage = Url{"https://link.twitch.tv/SharedChatViewer"},
    });
}

EmotePtr parseEmote(TwitchChannel *twitchChannel, EmoteNameView name)
{
    // Emote order:
    //  - FrankerFaceZ Channel
    //  - BetterTTV Channel
    //  - 7TV Channel
    //  - FrankerFaceZ Global
    //  - BetterTTV Global
    //  - 7TV Global

    const auto *globalFfzEmotes = getApp()->getFfzEmotes();
    const auto *globalBttvEmotes = getApp()->getBttvEmotes();
    const auto *globalSeventvEmotes = getApp()->getSeventvEmotes();

    std::optional<EmotePtr> emote{};

    if (twitchChannel != nullptr)
    {
        // Check for channel emotes

        emote = twitchChannel->ffzEmote(name);
        if (emote)
        {
            return *emote;
        }

        emote = twitchChannel->bttvEmote(name);
        if (emote)
        {
            return *emote;
        }

        emote = twitchChannel->seventvEmote(name);
        if (emote)
        {
            return *emote;
        }
    }

    // Check for global emotes

    emote = globalFfzEmotes->emote(name);
    if (emote)
    {
        return *emote;
    }

    emote = globalBttvEmotes->emote(name);
    if (emote)
    {
        return *emote;
    }

    emote = globalSeventvEmotes->globalEmote(name);
    if (emote)
    {
        return *emote;
    }

    return {};
}

std::pair<QString, bool> parseMessageType(Communi::TagsRef tags)
{
    auto msgId = tags.getOrEmpty("msg-id");

    bool mirrored = msgId == "sharedchatnotice";

    if (mirrored)
    {
        msgId = tags.getOrEmpty("source-msg-id");
    }

    // TODO: room-id & source-room-id comparison?

    return {msgId, mirrored};
}

struct TokenizedText {
    QStringView text;
};
struct TokenizedEmote {
    EmotePtr emote;
    bool trailingSpace = true;
    bool lastEmote = false;
};
struct TokenizedGif {
    QString id;
    QStringView originalText;
};
struct TokenizedEmoji {
    EmotePtr emote;
};

bool isEmoteOccurrence(const TwitchSpecialOccurrence &special)
{
    return std::holds_alternative<TwitchEmoteOccurrence>(special.data);
}

/// Tokenizes `text` into words and special Twitch items (emotes).
///
/// `visitor` gets called with one of `TokenizedText`, `TokenizedEmote`,
/// `TokenizedGif`.
void tokenizeWords(QStringView text,
                   std::span<const TwitchSpecialOccurrence> specials,
                   auto &&visitor)
{
    const char16_t *const start = text.utf16();
    const char16_t *const end = text.utf16() + text.size();

    const char16_t *current = start;
    const char16_t *wordBegin = nullptr;
    while (current != end)
    {
        bool isSpecial =
            !specials.empty() && (current - start) == specials[0].start;
        bool isSpace = *current == u' ';
        // Eat the last word if there was one.
        if ((isSpecial || isSpace) && wordBegin)
        {
            visitor(TokenizedText{
                .text = QStringView(wordBegin, current),
            });
            wordBegin = nullptr;
        }

        if (isSpecial)
        {
            const auto &special = specials[0];
            if (current + special.length > end)
            {
                // We should never get out of bounds here as we compute the end
                // ourselves.
                assert(false && "faulty tag parsing");
                return;
            }
            QStringView originalText(current,
                                     static_cast<qsizetype>(special.length));
            current += special.length;

            // A special item at the end always has a trailing space.
            bool trailingSpace = current == end || *current == ' ';
            std::visit(variant::Overloaded{
                           [&](const TwitchEmoteOccurrence &emote) {
                               visitor(TokenizedEmote{
                                   .emote = emote.ptr,
                                   .trailingSpace = trailingSpace,
                                   .lastEmote = std::ranges::none_of(
                                       specials.subspan(1), isEmoteOccurrence),
                               });
                           },
                           [&](const TwitchGifOccurrence &gif) {
                               visitor(TokenizedGif{
                                   .id = gif.id,
                                   .originalText = originalText,
                               });
                           }},
                       special.data);

            specials = specials.subspan(1);
            continue;
        }

        if (!isSpace && !wordBegin)
        {
            wordBegin = current;
        }
        ++current;
    }

    if (wordBegin)
    {
        visitor(TokenizedText{
            .text = QStringView(wordBegin, end),
        });
    }
}

/// Tokenizes `text` into words, Twitch emotes, and emojis.
///
/// `visitor` gets called with one of `TokenizedText`, `TokenizedEmote`,
/// `TokenizedGif`, `TokenizedEmoji`.
void tokenizeWordsWithEmoji(QStringView text,
                            std::span<const TwitchSpecialOccurrence> emotes,
                            auto &&visitor)
{
    tokenizeWords(
        text, emotes,
        variant::Overloaded{
            [&](TokenizedText tok) {
                for (const auto &item :
                     getApp()->getEmotes()->getEmojis()->parse(tok.text))
                {
                    std::visit(variant::Overloaded{
                                   [&](const EmotePtr &emote) {
                                       visitor(TokenizedEmoji{
                                           .emote = emote,
                                       });
                                   },
                                   [&](QStringView text) {
                                       visitor(TokenizedText{
                                           .text = text,
                                       });
                                   },
                               },
                               item);
                }
            },
            [&](const TokenizedEmote &emote) {
                visitor(emote);
            },
            [&](const TokenizedGif &gif) {
                visitor(gif);
            }});
}

}  // namespace

namespace chatterino {

MessagePtr makeSystemMessage(const QString &text)
{
    return MessageBuilder(systemMessage, text).release();
}

MessagePtr makeSystemMessage(const QString &text, const QTime &time)
{
    return MessageBuilder(systemMessage, text, time).release();
}

MessageBuilder::MessageBuilder()
    : message_(std::make_shared<Message>())
{
}

MessageBuilder::MessageBuilder(SystemMessageTag, const QString &text,
                               const QTime &time)
    : MessageBuilder()
{
    this->emplace<TimestampElement>(time);

    // check system message for links
    // (e.g. needed for sub ticket message in sub only mode)
    const QStringList textFragments =
        text.split(SPACE_REGEX, Qt::SkipEmptyParts);
    for (const auto &word : textFragments)
    {
        auto link = linkparser::parse(word);
        if (link)
        {
            this->addLink(*link, word);
            continue;
        }

        this->appendOrEmplaceText(word, MessageColor::System);
    }
    this->message().flags.set(MessageFlag::System);
    this->message().flags.set(MessageFlag::DoNotTriggerNotification);
    this->message().messageText = text;
    this->message().searchText = text;
}

std::pair<MessagePtrMut, HighlightAlert>
    MessageBuilder::makeSystemMessageWithUser(
        const QString &text, const QString &loginName,
        const QString &displayName, const MessageColor &userColor,
        const QTime &time, const Communi::IrcMessage &ircMessage,
        TwitchChannel *channel)
{
    MessageBuilder builder;
    builder.emplace<TimestampElement>(time);

    const auto textFragments = text.split(SPACE_REGEX, Qt::SkipEmptyParts);
    for (const auto &word : textFragments)
    {
        if (word == displayName)
        {
            builder.emplace<MentionElement>(displayName, loginName,
                                            MessageColor::System, userColor);
            continue;
        }

        builder.appendOrEmplaceText(word, MessageColor::System);
    }

    builder->flags.set(MessageFlag::System);
    builder->flags.set(MessageFlag::DoNotTriggerNotification);
    builder->messageText = text;
    builder->searchText = text;

    auto tags = ircMessage.tags();

    builder.parseMessageTags(tags, channel, true);

    HighlightAlert highlight = builder.parseHighlights(tags, text, {}, channel);
    if (tags.has("historical"))
    {
        // TODO: This logic should probably move into builder.parseHighlights
        highlight.sound.clear();
        highlight.windowAlert = false;
    }

    return {builder.release(), highlight};
}

std::pair<MessagePtrMut, HighlightAlert> MessageBuilder::makeSubgiftMessage(
    Communi::TagsRef tags, const QTime &time, TwitchChannel *channel)
{
    auto text = parseTagString(tags.getOrEmpty("system-msg"));

    if (auto monthsStr = tags.get("msg-param-gift-months"))
    {
        int months = monthsStr->toInt();
        if (months > 1)
        {
            auto plan = tags.getOrEmpty("msg-param-sub-plan");
            QString name = ANONYMOUS_GIFTER_ID == tags.getOrEmpty("user-id")
                               ? "An anonymous user"
                               : tags.getOrEmpty("display-name");
            text =
                QString("%1 gifted %2 months of a Tier %3 sub to %4!")
                    .arg(name, QString::number(months),
                         plan.isEmpty() ? '1' : plan.at(0),
                         tags.getOrEmpty("msg-param-recipient-display-name"));

            if (auto countStr = tags.get("msg-param-sender-count"))
            {
                int count = countStr->toInt();
                if (count > months)
                {
                    text += QString(" They've gifted %1 months in the channel.")
                                .arg(QString::number(count));
                }
            }
        }
    }

    const auto *userDataController = getApp()->getUserData();
    assert(userDataController != nullptr);

    MessageBuilder builder;
    builder.emplace<TimestampElement>(time);

    auto gifterLogin = tags.getOrEmpty("login");
    auto gifterDisplayName = tags.getOrEmpty("display-name");
    if (gifterDisplayName.isEmpty())
    {
        gifterDisplayName = gifterLogin;
    }

    auto gifterColor =
        twitch::getUserColor(
            {
                .userLogin = gifterLogin,
                .userID = tags.getOrEmpty("user-id"),
                .userDataController = userDataController,
                .channelChatters = channel,
                .color = QColor::fromString(tags.getOrEmpty("color")),
            })
            .value_or(MessageColor::System);

    auto recipientLogin = tags.getOrEmpty("msg-param-recipient-user-name");
    if (recipientLogin.isEmpty())
    {
        recipientLogin = tags.getOrEmpty("msg-param-recipient-name");
    }
    auto recipientDisplayName =
        tags.getOrEmpty("msg-param-recipient-display-name");
    if (recipientDisplayName.isEmpty())
    {
        recipientDisplayName = recipientLogin;
    }

    auto recipientColor =
        twitch::getUserColor(
            {
                .userLogin = recipientLogin,
                .userID = tags.getOrEmpty("msg-param-recipient-id"),

                .userDataController = userDataController,
                .channelChatters = channel,
            })
            .value_or(MessageColor::System);

    const auto textFragments = text.split(SPACE_REGEX, Qt::SkipEmptyParts);
    for (const auto &word : textFragments)
    {
        if (word == gifterDisplayName)
        {
            builder.emplace<MentionElement>(gifterDisplayName, gifterLogin,
                                            MessageColor::System, gifterColor);
            continue;
        }
        if (word.endsWith('!') &&
            word.size() == recipientDisplayName.size() + 1 &&
            word.startsWith(recipientDisplayName))
        {
            builder
                .emplace<MentionElement>(recipientDisplayName, recipientLogin,
                                         MessageColor::System, recipientColor)
                ->setTrailingSpace(false);
            builder.emplace<TextElement>(u"!"_s, MessageElementFlag::Text,
                                         MessageColor::System);
            continue;
        }

        builder.appendOrEmplaceText(word, MessageColor::System);
    }

    builder->flags.set(MessageFlag::System);
    builder->messageText = text;
    builder->searchText = text;

    builder.parseMessageTags(tags, channel, true);

    HighlightAlert highlight = builder.parseHighlights(tags, "", {}, channel);
    if (tags.has("historical"))
    {
        // TODO: This logic should probably move into builder.parseHighlights
        highlight.sound.clear();
        highlight.windowAlert = false;
    }

    return {builder.release(), highlight};
}

MessageBuilder::MessageBuilder(TimeoutMessageTag, const QString &timeoutUser,
                               const QString &sourceUser,
                               const QString &channel,
                               const QString &systemMessageText, uint32_t times,
                               const QDateTime &time)
    : MessageBuilder()
{
    QString usernameText = systemMessageText.split(" ").at(0);
    QString remainder = systemMessageText.mid(usernameText.length() + 1);
    bool timeoutUserIsFirst =
        usernameText == "You" || timeoutUser == usernameText;
    QString messageText;

    this->emplace<TimestampElement>(time.time());
    this->emplaceSystemTextAndUpdate(usernameText, messageText)
        ->setLink(
            {Link::UserInfo, timeoutUserIsFirst ? timeoutUser : sourceUser});

    auto appendUser = [&](const QString &name) {
        auto pos = remainder.indexOf(name);
        if (pos > 0)
        {
            QString start = remainder.mid(0, pos - 1);
            remainder = remainder.mid(pos + name.length());

            this->emplaceSystemTextAndUpdate(start, messageText);
            auto *el = this->emplaceSystemTextAndUpdate(name, messageText)
                           ->setLink({Link::UserInfo, name});
            if (remainder.startsWith(' '))
            {
                removeFirstQS(remainder);
            }
            else
            {
                assert(messageText.endsWith(' '));
                removeLastQS(messageText);
                el->setTrailingSpace(false);
            }
        }
    };

    if (!sourceUser.isEmpty())
    {
        // the second username in the message
        appendUser(timeoutUserIsFirst ? sourceUser : timeoutUser);
    }

    if (!channel.isEmpty())
    {
        appendUser(channel);
    }

    this->emplaceSystemTextAndUpdate(
        QString("%1 (%2 times)").arg(remainder.trimmed()).arg(times),
        messageText);

    this->message().messageText = messageText;
    this->message().searchText = messageText;
    this->message().timestamp = time;
}

MessageBuilder::MessageBuilder(TimeoutMessageTag, const QString &username,
                               const QString &durationInSeconds,
                               bool multipleTimes, const QDateTime &time)
    : MessageBuilder()
{
    QString fullText;
    QString text;

    this->emplace<TimestampElement>(time.time());
    this->emplaceSystemTextAndUpdate(username, fullText)
        ->setLink({Link::UserInfo, username});

    if (!durationInSeconds.isEmpty())
    {
        text.append("has been timed out");

        // TODO: Implement who timed the user out

        text.append(" for ");
        bool ok = true;
        int timeoutSeconds = durationInSeconds.toInt(&ok);
        if (ok)
        {
            text.append(formatTime(timeoutSeconds));
        }
    }
    else
    {
        text.append("has been permanently banned");
    }

    text.append(".");

    if (multipleTimes)
    {
        text.append(" (multiple times)");
    }

    this->message().flags.set(MessageFlag::System);
    this->message().flags.set(MessageFlag::Timeout);
    this->message().flags.set(MessageFlag::ModerationAction);
    this->message().flags.set(MessageFlag::DoNotTriggerNotification);
    this->message().timeoutUser = username;

    this->emplaceSystemTextAndUpdate(text, fullText);
    this->message().messageText = fullText;
    this->message().searchText = fullText;
    this->message().timestamp = time;
}

MessageBuilder::MessageBuilder(LiveUpdatesAddEmoteMessageTag /*unused*/,
                               const QString &platform, const QString &actor,
                               const std::vector<QString> &emoteNames,
                               const QDateTime &time)
    : MessageBuilder()
{
    auto text =
        formatUpdatedEmoteList(platform, emoteNames, true, actor.isEmpty());

    this->emplace<TimestampElement>(time.time());
    if (!actor.isEmpty())
    {
        this->emplace<TextElement>(actor, MessageElementFlag::Username,
                                   MessageColor::System)
            ->setLink({Link::UserInfo, actor});
    }
    this->emplace<TextElement>(text, MessageElementFlag::Text,
                               MessageColor::System);

    QString finalText;
    if (actor.isEmpty())
    {
        finalText = text;
    }
    else
    {
        finalText = QString("%1 %2").arg(actor, text);
    }

    this->message().loginName = actor;
    this->message().messageText = finalText;
    this->message().searchText = finalText;
    this->message().timestamp = time;

    this->message().flags.set(MessageFlag::System);
    this->message().flags.set(MessageFlag::LiveUpdatesAdd);
    this->message().flags.set(MessageFlag::DoNotTriggerNotification);
}

MessageBuilder::MessageBuilder(LiveUpdatesRemoveEmoteMessageTag /*unused*/,
                               const QString &platform, const QString &actor,
                               const std::vector<QString> &emoteNames,
                               const QDateTime &time)
    : MessageBuilder()
{
    auto text =
        formatUpdatedEmoteList(platform, emoteNames, false, actor.isEmpty());

    this->emplace<TimestampElement>(time.time());
    if (!actor.isEmpty())
    {
        this->emplace<TextElement>(actor, MessageElementFlag::Username,
                                   MessageColor::System)
            ->setLink({Link::UserInfo, actor});
    }
    this->emplace<TextElement>(text, MessageElementFlag::Text,
                               MessageColor::System);

    QString finalText;
    if (actor.isEmpty())
    {
        finalText = text;
    }
    else
    {
        finalText = QString("%1 %2").arg(actor, text);
    }

    this->message().loginName = actor;
    this->message().messageText = finalText;
    this->message().searchText = finalText;
    this->message().timestamp = time;

    this->message().flags.set(MessageFlag::System);
    this->message().flags.set(MessageFlag::LiveUpdatesRemove);
    this->message().flags.set(MessageFlag::DoNotTriggerNotification);
}

MessageBuilder::MessageBuilder(LiveUpdatesUpdateEmoteMessageTag /*unused*/,
                               const QString &platform, const QString &actor,
                               const QString &emoteName,
                               const QString &oldEmoteName)
    : MessageBuilder()
{
    QString text;
    if (actor.isEmpty())
    {
        text = "Renamed";
    }
    else
    {
        text = "renamed";
    }
    text +=
        QString(" %1 emote %2 to %3.").arg(platform, oldEmoteName, emoteName);

    this->emplace<TimestampElement>();
    if (!actor.isEmpty())
    {
        this->emplace<TextElement>(actor, MessageElementFlag::Username,
                                   MessageColor::System)
            ->setLink({Link::UserInfo, actor});
    }
    this->emplace<TextElement>(text, MessageElementFlag::Text,
                               MessageColor::System);

    QString finalText;
    if (actor.isEmpty())
    {
        finalText = text;
    }
    else
    {
        finalText = QString("%1 %2").arg(actor, text);
    }

    this->message().loginName = actor;
    this->message().messageText = finalText;
    this->message().searchText = finalText;

    this->message().flags.set(MessageFlag::System);
    this->message().flags.set(MessageFlag::LiveUpdatesUpdate);
    this->message().flags.set(MessageFlag::DoNotTriggerNotification);
}

MessageBuilder::MessageBuilder(LiveUpdatesUpdateEmoteSetMessageTag /*unused*/,
                               const QString &platform, const QString &actor,
                               const QString &emoteSetName)
    : MessageBuilder()
{
    auto text = QString("switched the active %1 Emote Set to \"%2\".")
                    .arg(platform, emoteSetName);

    this->emplace<TimestampElement>();
    this->emplace<TextElement>(actor, MessageElementFlag::Username,
                               MessageColor::System)
        ->setLink({Link::UserInfo, actor});
    this->emplace<TextElement>(text, MessageElementFlag::Text,
                               MessageColor::System);

    auto finalText = QString("%1 %2").arg(actor, text);

    this->message().loginName = actor;
    this->message().messageText = finalText;
    this->message().searchText = finalText;

    this->message().flags.set(MessageFlag::System);
    this->message().flags.set(MessageFlag::LiveUpdatesUpdate);
    this->message().flags.set(MessageFlag::DoNotTriggerNotification);
}

MessageBuilder::MessageBuilder(ImageUploaderResultTag /*unused*/,
                               const QString &imageLink,
                               const QString &deletionLink,
                               size_t imagesStillQueued, size_t secondsLeft)
    : MessageBuilder()
{
    this->message().flags.set(MessageFlag::System);
    this->message().flags.set(MessageFlag::DoNotTriggerNotification);

    this->emplace<TimestampElement>();

    using MEF = MessageElementFlag;
    auto addText = [this](QString text,
                          MessageColor color =
                              MessageColor::System) -> TextElement * {
        this->message().searchText += text;
        this->message().messageText += text;
        return this->emplace<TextElement>(text, MEF::Text, color);
    };

    addText("Your image has been uploaded to");

    // ASSUMPTION: the user gave this uploader configuration to the program
    // therefore they trust that the host is not wrong/malicious. This doesn't obey getSettings()->lowercaseDomains.
    // This also ensures that the LinkResolver doesn't get these links.
    addText(imageLink, MessageColor::Link)
        ->setLink({Link::Url, imageLink})
        ->setTrailingSpace(!deletionLink.isEmpty());

    if (!deletionLink.isEmpty())
    {
        addText("(Deletion link:");
        addText(deletionLink, MessageColor::Link)
            ->setLink({Link::Url, deletionLink})
            ->setTrailingSpace(false);
        addText(")")->setTrailingSpace(false);
    }
    addText(".");

    if (imagesStillQueued == 0)
    {
        return;
    }

    addText(QString("%1 left. Please wait until all of them are uploaded. "
                    "About %2 seconds left.")
                .arg(imagesStillQueued)
                .arg(secondsLeft));
}

Message *MessageBuilder::operator->()
{
    return this->message_.get();
}

Message &MessageBuilder::message()
{
    return *this->message_;
}

MessagePtrMut MessageBuilder::release()
{
    std::shared_ptr<Message> ptr;
    this->message_.swap(ptr);
    return ptr;
}

std::weak_ptr<const Message> MessageBuilder::weakOf()
{
    return this->message_;
}

void MessageBuilder::append(std::unique_ptr<MessageElement> element)
{
    this->message().elements.push_back(std::move(element));
}

void MessageBuilder::addLink(const linkparser::Parsed &parsedLink,
                             QStringView source)
{
    QString lowercaseLinkString;
    QString origLink = parsedLink.link.toString();
    QString fullUrl;

    if (parsedLink.protocol.isNull())
    {
        fullUrl = QStringLiteral("http://") + origLink;
    }
    else
    {
        lowercaseLinkString += parsedLink.protocol;
        fullUrl = origLink;
    }

    lowercaseLinkString += parsedLink.host.toString().toLower();
    lowercaseLinkString += parsedLink.rest;

    auto textColor = MessageColor(MessageColor::Link);

    if (parsedLink.hasPrefix(source))
    {
        this->emplace<TextElement>(parsedLink.prefix(source).toString(),
                                   MessageElementFlag::Text, this->textColor_)
            ->setTrailingSpace(false);
    }
    auto *el = this->emplace<LinkElement>(
        LinkElement::Parsed{.lowercase = lowercaseLinkString,
                            .original = origLink},
        fullUrl, MessageElementFlag::Text, textColor);
    if (parsedLink.hasSuffix(source))
    {
        el->setTrailingSpace(false);
        this->emplace<TextElement>(parsedLink.suffix(source).toString(),
                                   MessageElementFlag::Text, this->textColor_);
    }

    getApp()->getLinkResolver()->resolve(el->linkInfo());
}

bool MessageBuilder::isIgnored(const QString &originalMessage,
                               const QString &userID, const Channel *channel)
{
    return isIgnoredMessage({
        .message = originalMessage,
        .twitchUserID = userID,
        .isMod = channel->isMod(),
        .isBroadcaster = channel->isBroadcaster(),
    });
}

MessageElement *MessageBuilder::appendOrEmplaceText(
    const QString &text, MessageColor color, MessageElementFlags messageFlags)
{
    auto fallback = [&] {
        return this->emplace<TextElement>(text, messageFlags, color);
    };
    if (this->message_->elements.empty())
    {
        return fallback();
    }

    auto *back =
        dynamic_cast<TextElement *>(this->message_->elements.back().get());
    if (!back ||                                 //
        dynamic_cast<MentionElement *>(back) ||  //
        dynamic_cast<LinkElement *>(back) ||     //
        !back->hasTrailingSpace() ||             //
        back->getFlags() != messageFlags ||      //
        back->color() != color)
    {
        return fallback();
    }

    back->appendText(text);

    return back;
}

void MessageBuilder::appendOrEmplaceSystemTextAndUpdate(const QString &text,
                                                        QString &toUpdate)
{
    toUpdate.append(text);
    toUpdate.append(' ');
    this->appendOrEmplaceText(text, MessageColor::System);
}

void MessageBuilder::triggerHighlights(const Channel *channel,
                                       const HighlightAlert &alert)
{
    if (!alert.windowAlert && alert.sound.isEmpty())
    {
        return;
    }
    actuallyTriggerHighlights(channel->getName(), alert.sound,
                              alert.windowAlert);
}

void MessageBuilder::appendChannelPointRewardMessage(
    const ChannelPointReward &reward, bool isMod, bool isBroadcaster)
{
    if (isIgnoredMessage({
            .message = {},
            .twitchUserID = reward.user.id,
            .isMod = isMod,
            .isBroadcaster = isBroadcaster,
        }))
    {
        return;
    }

    this->emplace<TimestampElement>();
    QString redeemed = "Redeemed";
    QStringList textList;
    if (!reward.isUserInputRequired)
    {
        this->emplace<TextElement>(
                reward.user.login, MessageElementFlag::ChannelPointReward,
                MessageColor::Text, FontStyle::ChatMediumBold)
            ->setLink({Link::UserInfo, reward.user.login});
        redeemed = "redeemed";
        textList.append(reward.user.login);
    }
    this->emplace<TextElement>(redeemed,
                               MessageElementFlag::ChannelPointReward);
    if (reward.id == "CELEBRATION")
    {
        const auto emotePtr =
            getApp()->getEmotes()->getTwitchEmotes()->getOrCreateEmote(
                EmoteId{reward.emoteId}, EmoteName{reward.emoteName});
        this->emplace<EmoteElement>(emotePtr,
                                    MessageElementFlag::ChannelPointReward,
                                    MessageColor::Text);
    }
    this->emplace<TextElement>(reward.title,
                               MessageElementFlag::ChannelPointReward,
                               MessageColor::Text, FontStyle::ChatMediumBold);
    this->emplace<ScalingImageElement>(
        reward.image, MessageElementFlag::ChannelPointRewardImage);
    this->emplace<TextElement>(QString::number(reward.cost),
                               MessageElementFlag::ChannelPointReward,
                               MessageColor::Text, FontStyle::ChatMediumBold);
    if (reward.isBits)
    {
        this->emplace<TextElement>(
            "bits", MessageElementFlag::ChannelPointReward, MessageColor::Text,
            FontStyle::ChatMediumBold);
    }
    if (reward.isUserInputRequired)
    {
        this->emplace<LinebreakElement>(MessageElementFlag::ChannelPointReward);
    }

    this->message().flags.set(MessageFlag::RedeemedChannelPointReward);

    textList.append({redeemed, reward.title, QString::number(reward.cost)});
    this->message().messageText = textList.join(" ");
    this->message().searchText = textList.join(" ");
    if (!reward.user.login.isEmpty())
    {
        this->message().loginName = reward.user.login;
    }

    this->message().reward = std::make_shared<ChannelPointReward>(reward);
}

std::pair<MessagePtr, HighlightAlert>
    MessageBuilder::makeChannelPointRewardMessage(
        const ChannelPointReward &reward, bool isMod, bool isBroadcaster,
        Channel *channel)
{
    MessageBuilder builder;
    builder->channelName = channel->getName();

    builder.appendChannelPointRewardMessage(reward, isMod, isBroadcaster);

    QVariantMap tagsMap;
    Communi::TagsRef tags(tagsMap);
    auto highlights = builder.parseHighlights(tags, "", {}, channel);

    return {builder.release(), highlights};
}

MessagePtr MessageBuilder::makeLiveMessage(const HelixMinimalUser &channel,
                                           const QString &title,
                                           MessageFlags extraFlags)
{
    MessageBuilder builder;

    const auto channelName =
        channel.formatted(getSettings()->usernameDisplayMode.getEnum());
    builder.emplace<TimestampElement>();
    builder.emplace<MentionElement>(channelName, channel.login,
                                    MessageColor::Text, MessageColor::Text,
                                    MessageElementFlag::Username);

    QString text;
    if (getSettings()->showTitleInLiveMessage)
    {
        text = QString("%1 is live: %2").arg(channelName, title);
        builder.emplace<TextElement>("is live:", MessageElementFlag::Text,
                                     MessageColor::Text);
        builder.emplace<TextElement>(title, MessageElementFlag::Text,
                                     MessageColor::Text);
    }
    else
    {
        text = QString("%1 is live!").arg(channelName);
        builder.emplace<TextElement>("is live!", MessageElementFlag::Text,
                                     MessageColor::Text);
    }

    builder.message().messageText = text;
    builder.message().searchText = text;
    builder.message().id = channel.id;

    if (!extraFlags.isEmpty())
    {
        builder.message().flags.set(extraFlags);
    }

    return builder.release();
}

MessagePtr MessageBuilder::makeOfflineSystemMessage(
    const HelixMinimalUser &channel)
{
    MessageBuilder builder;
    const auto channelName =
        channel.formatted(getSettings()->usernameDisplayMode.getEnum());
    builder.emplace<TimestampElement>();
    builder.message().flags.set(MessageFlag::System);
    builder.message().flags.set(MessageFlag::DoNotTriggerNotification);
    builder.emplace<MentionElement>(channelName, channel.login,
                                    MessageColor::System, MessageColor::System,
                                    MessageElementFlag::Username);
    builder.emplace<TextElement>("is now offline.", MessageElementFlag::Text,
                                 MessageColor::System);
    auto text = QString("%1 is now offline.").arg(channelName);
    builder.message().messageText = text;
    builder.message().searchText = text;
    builder.message().id = channel.id;

    return builder.release();
}

MessagePtr MessageBuilder::makeHostingSystemMessage(const QString &channelName,
                                                    bool hostOn)
{
    MessageBuilder builder;
    QString text;
    builder.emplace<TimestampElement>();
    builder.message().flags.set(MessageFlag::System);
    builder.message().flags.set(MessageFlag::DoNotTriggerNotification);
    if (hostOn)
    {
        builder.emplace<TextElement>("Now hosting", MessageElementFlag::Text,
                                     MessageColor::System);
        builder
            .emplace<TextElement>(
                channelName + ".", MessageElementFlag::Username,
                MessageColor::System, FontStyle::ChatMediumBold)
            ->setLink({Link::UserInfo, channelName});
        text = QString("Now hosting %1.").arg(channelName);
    }
    else
    {
        builder
            .emplace<TextElement>(channelName, MessageElementFlag::Username,
                                  MessageColor::System,
                                  FontStyle::ChatMediumBold)
            ->setLink({Link::UserInfo, channelName});
        builder.emplace<TextElement>("has gone offline. Exiting host mode.",
                                     MessageElementFlag::Text,
                                     MessageColor::System);
        text =
            QString("%1 has gone offline. Exiting host mode.").arg(channelName);
    }
    builder.message().messageText = text;
    builder.message().searchText = text;
    return builder.release();
}

MessagePtr MessageBuilder::makeDeletionMessageFromIRC(
    const MessagePtr &originalMessage)
{
    MessageBuilder builder;

    builder.emplace<TimestampElement>();
    builder.message().flags.set(MessageFlag::System);
    builder.message().flags.set(MessageFlag::DoNotTriggerNotification);
    builder.message().flags.set(MessageFlag::ModerationAction);
    // TODO(mm2pl): If or when jumping to a single message gets implemented a link,
    // add a link to the originalMessage
    builder.emplace<TextElement>("A message from", MessageElementFlag::Text,
                                 MessageColor::System);
    builder
        .emplace<TextElement>(originalMessage->displayName,
                              MessageElementFlag::Username,
                              MessageColor::System, FontStyle::ChatMediumBold)
        ->setLink({Link::UserInfo, originalMessage->loginName});
    builder.emplace<TextElement>("was deleted:", MessageElementFlag::Text,
                                 MessageColor::System);

    auto deletedMessageText = originalMessage->messageText;
    auto limit = getSettings()->deletedMessageLengthLimit.getValue();
    if (limit > 0 && deletedMessageText.length() > limit)
    {
        deletedMessageText = deletedMessageText.left(limit) + "…";
    }

    builder
        .emplace<TextElement>(deletedMessageText, MessageElementFlag::Text,
                              MessageColor::Text)
        ->setLink({Link::JumpToMessage, originalMessage->id});
    builder.message().timeoutUser = "msg:" + originalMessage->id;

    const auto deletionText =
        QString("A message from %1 was deleted: %2")
            .arg(originalMessage->loginName, deletedMessageText);
    builder.message().messageText = deletionText;
    builder.message().searchText = deletionText;

    return builder.release();
}

MessagePtr MessageBuilder::makeListOfUsersMessage(QString prefix,
                                                  QStringList users,
                                                  Channel *channel,
                                                  MessageFlags extraFlags)
{
    MessageBuilder builder;

    QString text = prefix + users.join(", ");

    builder.message().messageText = text;
    builder.message().searchText = text;

    builder.emplace<TimestampElement>();
    builder.message().flags.set(MessageFlag::System);
    builder.message().flags.set(MessageFlag::DoNotTriggerNotification);
    builder.emplace<TextElement>(prefix, MessageElementFlag::Text,
                                 MessageColor::System);
    bool isFirst = true;
    auto *tc = dynamic_cast<TwitchChannel *>(channel);
    for (const QString &username : users)
    {
        if (!isFirst)
        {
            // this is used to add the ", " after each but the last entry
            builder.emplace<TextElement>(",", MessageElementFlag::Text,
                                         MessageColor::System);
        }
        isFirst = false;

        MessageColor color = MessageColor::System;

        if (tc)
        {
            if (auto userColor = tc->getUserColor(username);
                userColor.isValid())
            {
                color = MessageColor(userColor);
            }
        }

        // TODO: Ensure we make use of display name / username(login name) correctly here
        builder
            .emplace<MentionElement>(username, username, MessageColor::System,
                                     color)
            ->setTrailingSpace(false);
    }

    if (!extraFlags.isEmpty())
    {
        builder.message().flags.set(extraFlags);
    }

    return builder.release();
}

MessagePtr MessageBuilder::makeListOfUsersMessage(
    QString prefix, const std::vector<HelixModerator> &users, Channel *channel,
    MessageFlags extraFlags)
{
    MessageBuilder builder;

    QString text = prefix;

    builder.emplace<TimestampElement>();
    builder.message().flags.set(MessageFlag::System);
    builder.message().flags.set(MessageFlag::DoNotTriggerNotification);
    builder.emplace<TextElement>(prefix, MessageElementFlag::Text,
                                 MessageColor::System);
    bool isFirst = true;
    auto *tc = dynamic_cast<TwitchChannel *>(channel);
    for (const auto &user : users)
    {
        if (!isFirst)
        {
            // this is used to add the ", " after each but the last entry
            builder.emplace<TextElement>(",", MessageElementFlag::Text,
                                         MessageColor::System);
            text += QString(", %1").arg(user.userName);
        }
        else
        {
            text += user.userName;
        }
        isFirst = false;

        MessageColor color = MessageColor::System;

        if (tc)
        {
            if (auto userColor = tc->getUserColor(user.userLogin);
                userColor.isValid())
            {
                color = MessageColor(userColor);
            }
        }

        builder
            .emplace<MentionElement>(user.userName, user.userLogin,
                                     MessageColor::System, color)
            ->setTrailingSpace(false);
    }

    builder.message().messageText = text;
    builder.message().searchText = text;

    if (!extraFlags.isEmpty())
    {
        builder.message().flags.set(extraFlags);
    }

    return builder.release();
}

MessagePtrMut MessageBuilder::makeMissingScopesMessage(
    const QString &missingScopes)
{
    QString warnText =
        u"Your account is missing the following permission(s): " %
        missingScopes % u". Some features might not work correctly.";
    auto linkText = u"Consider re-adding your account."_s;

    MessageBuilder builder;
    QString text = warnText % ' ' % linkText;
    builder->messageText = text;
    builder->searchText = text;
    builder->flags.set(MessageFlag::System,
                       MessageFlag::DoNotTriggerNotification);

    builder.emplace<TimestampElement>();
    builder.emplace<TextElement>(warnText, MessageElementFlag::Text,
                                 MessageColor::System);
    builder
        .emplace<TextElement>(linkText, MessageElementFlag::Text,
                              MessageColor::Link)
        ->setLink({Link::OpenAccountsPage, {}});

    return builder.release();
}

MessagePtrMut MessageBuilder::makeClearChatMessage(const QDateTime &now,
                                                   const QString &actor,
                                                   const QString &channelName,
                                                   uint32_t count)
{
    MessageBuilder builder;
    builder.emplace<TimestampElement>(now.time());
    builder->channelName = channelName;
    builder->count = count;
    builder->timestamp = now;
    builder.message().flags.set(
        MessageFlag::System, MessageFlag::DoNotTriggerNotification,
        MessageFlag::ClearChat, MessageFlag::ModerationAction);

    QString messageText;
    if (actor.isEmpty())
    {
        builder.emplaceSystemTextAndUpdate(
            "Chat has been cleared by a moderator.", messageText);
    }
    else
    {
        builder.message().flags.set(MessageFlag::PubSub);
        builder.emplace<MentionElement>(actor, actor, MessageColor::System,
                                        MessageColor::System);
        messageText = actor + ' ';
        builder.emplaceSystemTextAndUpdate("cleared the chat.", messageText);
        builder->timeoutUser = actor;
    }

    if (count > 1)
    {
        builder.appendOrEmplaceSystemTextAndUpdate(
            '(' % QString::number(count) % u" times)", messageText);
    }

    builder->messageText = messageText;
    builder->searchText = messageText;

    return builder.release();
}

MessagePtrMut MessageBuilder::makePinSuccessMessage(QString text,
                                                    const QString &id)
{
    MessageBuilder builder;
    builder.emplace<TimestampElement>();
    builder->flags.set(MessageFlag::System,
                       MessageFlag::DoNotTriggerNotification,
                       MessageFlag::ModerationAction);
    QString searchText;
    builder.emplaceSystemTextAndUpdate("Pinned", searchText);

    if (text.isEmpty())
    {
        text = id;
        builder.emplaceSystemTextAndUpdate("message with ID", searchText);
    }

    if (text.length() > 50)
    {
        text = std::move(text).left(50) + "…";
    }
    searchText += text;

    builder
        .emplace<TextElement>(text, MessageElementFlag::Text,
                              MessageColor::Text)
        ->setLink({Link::JumpToMessage, id});

    builder->messageText = searchText;
    builder->searchText = searchText;
    return builder.release();
}

MessagePtrMut MessageBuilder::makeCurrentPinnedMessage(
    const TwitchChannel &chan, const HelixPinnedChatMessage &pin)
{
    MessageBuilder builder;
    builder->channelName = chan.getName();
    builder.emplace<TimestampElement>();
    builder->flags.set(MessageFlag::System,
                       MessageFlag::DoNotTriggerNotification);

    QString text = pin.pinnedBy.login + ' ';
    builder.emplace<MentionElement>(pin.pinnedBy.displayName,
                                    pin.pinnedBy.login, MessageColor::System,
                                    chan.getUserColor(pin.pinnedBy.login));
    builder.emplaceSystemTextAndUpdate("pinned a message", text);

    auto now = QDateTime::currentDateTimeUtc();
    builder.appendOrEmplaceSystemTextAndUpdate(
        formatTime(std::chrono::duration_cast<std::chrono::seconds>(
            now - pin.startsAt)),
        text);
    builder.appendOrEmplaceSystemTextAndUpdate("ago", text);
    if (pin.endsAt)
    {
        auto remaining =
            std::chrono::duration_cast<std::chrono::seconds>(*pin.endsAt - now);
        builder.appendOrEmplaceSystemTextAndUpdate(
            '(' % formatTime(remaining) % " remaining)", text);
    }
    else
    {
        builder.appendOrEmplaceSystemTextAndUpdate("until the stream ends",
                                                   text);
    }
    builder.appendOrEmplaceSystemTextAndUpdate("from", text);
    builder
        .emplace<MentionElement>(pin.sender.displayName, pin.sender.login,
                                 MessageColor::System,
                                 chan.getUserColor(pin.sender.login))
        ->setTrailingSpace(false);
    text += pin.sender.login;
    builder.appendOrEmplaceSystemTextAndUpdate(u":"_s, text);

    auto pinMessageText = pin.messageText;
    if (pinMessageText.length() > 50)
    {
        pinMessageText = pinMessageText.left(50) + "…";
    }

    builder
        .emplace<TextElement>(pinMessageText, MessageElementFlag::Text,
                              MessageColor::Text)
        ->setLink({Link::JumpToMessage, pin.messageID});
    builder->messageText = pinMessageText;
    builder->searchText = pinMessageText;
    return builder.release();
}

MessagePtrMut MessageBuilder::makePinnedMessageBody(
    TwitchChannel &channel, const HelixPinnedChatMessage &pin)
{
    MessageBuilder builder;
    bool copiedUsername = false;
    bool copiedContent = false;
    if (auto sourceMessage = channel.findMessageByID(pin.messageID))
    {
        savePinnedMessageBadgeMetadata(channel, *sourceMessage);
        builder->loginName = sourceMessage->loginName;
        builder->displayName = sourceMessage->displayName;
        builder->userID = sourceMessage->userID;
        builder->usernameColor = sourceMessage->usernameColor;
        builder->twitchBadges = sourceMessage->twitchBadges;
        builder->twitchBadgeInfos = sourceMessage->twitchBadgeInfos;
        builder->externalBadges = sourceMessage->externalBadges;
        for (const auto &element : sourceMessage->elements)
        {
            const auto flags = element->getFlags();
            if (flags.has(MessageElementFlag::Badges))
            {
                builder->elements.emplace_back(element->clone());
            }
            else if (flags.has(MessageElementFlag::Username))
            {
                builder->elements.emplace_back(element->clone());
                copiedUsername = true;
            }
            else if (flags.has(MessageElementFlag::Text) ||
                     flags.has(MessageElementFlag::Emote) ||
                     flags.has(MessageElementFlag::EmojiAll) ||
                     flags.has(MessageElementFlag::Mention))
            {
                builder->elements.emplace_back(element->clone());
                copiedContent = true;
            }
        }
    }

    if (!copiedUsername)
    {
        const auto userName = pin.sender.displayName.isEmpty()
                                  ? pin.sender.login
                                  : pin.sender.displayName;
        const auto cachedMetadata =
            loadPinnedMessageBadgeMetadata(channel, pin.messageID);
        auto color = cachedMetadata && cachedMetadata->usernameColor.isValid()
                         ? cachedMetadata->usernameColor
                         : channel.getUserColor(pin.sender.login);
        if (cachedMetadata)
        {
            builder->twitchBadges = cachedMetadata->twitchBadges;
            builder->twitchBadgeInfos = cachedMetadata->twitchBadgeInfos;
            appendBadges(&builder, cachedMetadata->twitchBadges,
                         cachedMetadata->twitchBadgeInfos, &channel);
        }
        if (const auto *userData = getApp()->getUserData();
            userData != nullptr && !pin.sender.id.isEmpty())
        {
            if (const auto user = userData->getUser(pin.sender.id);
                user && user->color)
            {
                color = *user->color;
            }
        }
        if (!color.isValid() && getSettings()->colorizeNicknames &&
            !pin.sender.id.isEmpty())
        {
            color = getRandomColor(pin.sender.id);
        }

        builder.appendChatterinoBadges(pin.sender.id);
        builder.appendFfzBadges(&channel, pin.sender.id);
        builder.appendBttvBadges(pin.sender.id);
        builder.appendSeventvBadges(pin.sender.id);

        builder->loginName = pin.sender.login;
        builder->displayName = userName;
        builder->usernameColor = color;
        builder
            .emplace<TextElement>(userName + ':', MessageElementFlag::Username,
                                  color.isValid()
                                      ? MessageColor::username(color)
                                      : MessageColor::Text,
                                  FontStyle::ChatMediumBold)
            ->setLink({Link::UserInfo, pin.sender.login});
    }

    TextState state{
        .twitchChannel = &channel,
    };
    if (!copiedContent)
    {
        std::vector<TwitchSpecialOccurrence> twitchSpecials;
        qsizetype searchStart = 0;
        for (const auto &fragment : pin.fragments)
        {
            if (fragment.emoteID.isEmpty() || fragment.text.isEmpty())
            {
                continue;
            }

            const auto start =
                pin.messageText.indexOf(fragment.text, searchStart);
            if (start < 0)
            {
                continue;
            }

            const auto name = EmoteName{fragment.text};
            const auto emote =
                getApp()->getEmotes()->getTwitchEmotes()->getOrCreateEmote(
                    EmoteId{fragment.emoteID}, name);
            twitchSpecials.emplace_back(TwitchSpecialOccurrence{
                .start = static_cast<int>(start),
                .length = static_cast<int>(fragment.text.size()),
                .data = TwitchEmoteOccurrence{.ptr = emote, .name = name},
            });
            searchStart = start + fragment.text.size();
        }

        builder.addWords(pin.messageText, twitchSpecials, state);
    }
    builder->id = pin.messageID;
    builder->messageText = pin.messageText;
    builder->searchText = pin.messageText;
    return builder.release();
}

std::pair<MessagePtrMut, HighlightAlert> MessageBuilder::makeIrcMessage(
    /* mutable */ Channel *channel, const Communi::IrcMessage *ircMessage,
    const MessageParseArgs &args, /* mutable */ QString content,
    const QString::size_type messageOffset,
    const std::shared_ptr<MessageThread> &thread, const MessagePtr &parent)
{
    assert(ircMessage != nullptr);
    assert(channel != nullptr);

    auto tags = ircMessage->tags();
    if (args.allowIgnore)
    {
        bool ignored = MessageBuilder::isIgnored(
            content, tags.getOrEmpty("user-id"), channel);
        if (ignored)
        {
            return {};
        }
    }

    const auto hasContent = !content.isEmpty();

    auto *twitchChannel = dynamic_cast<TwitchChannel *>(channel);

    auto userID = tags.getOrEmpty("user-id");

    MessageBuilder builder;
    // calculate timestamp
    builder->timestamp = calculateMessageTime(ircMessage);

    builder.parseUsernameColor(tags, userID);
    builder->userID = userID;

    if (args.isAction)
    {
        builder.textColor_ =
            MessageColor::username(builder.message_->usernameColor);
        builder->flags.set(MessageFlag::Action);
    }

    builder.parseUsername(ircMessage, twitchChannel,
                          args.trimSubscriberUsername);

    builder->flags.set(MessageFlag::Collapsed);

    bool senderIsBroadcaster = builder->loginName == channel->getName();
    bool userIsStaffOrBroadcaster = channel->isBroadcaster();

    builder->channelName = channel->getName();

    builder.parseMessageID(tags);

    MessageBuilder::parseRoomID(tags, twitchChannel);
    twitchChannel = builder.parseSharedChatInfo(tags, twitchChannel);

    // If it is a reward it has to be appended first
    if (!args.channelPointRewardId.isEmpty())
    {
        assert(twitchChannel != nullptr);
        auto reward =
            twitchChannel->channelPointReward(args.channelPointRewardId);
        if (reward)
        {
            builder.appendChannelPointRewardMessage(*reward, channel->isMod(),
                                                    channel->isBroadcaster());
        }
        builder->flags.set(MessageFlag::RedeemedChannelPointReward);
    }

    builder.appendChannelName(channel);

    if (tags.has("rm-deleted"))
    {
        builder->flags.set(MessageFlag::Disabled);
    }

    builder.parseMessageTags(tags, twitchChannel, hasContent);

    if (hasContent)
    {
        // Message has text contents
        if (tags.getOrEmpty("first-msg") == "1")
        {
            builder->flags.set(MessageFlag::FirstMessage);
        }

        if (auto bits = tags.get("bits"))
        {
            builder->flags.set(MessageFlag::CheerMessage);
            builder->bits = bits->toInt();
        }

        // reply threads
        builder.parseThread(content, tags, channel, thread, parent);

        // add timestamp
        builder.emplace<TimestampElement>(builder->timestamp.time());

        bool shouldAddModerationElements = [&] {
            if (senderIsBroadcaster)
            {
                // You cannot timeout the broadcaster
                return false;
            }

            if (tags.getOrEmpty("user-type") == "mod" &&
                !userIsStaffOrBroadcaster)
            {
                // You cannot timeout moderators UNLESS you are Twitch Staff or the broadcaster of the channel
                // TODO: This is actually incorrect now - Twitch Staff do not have universal permission to timeout moderators anymore
                return false;
            }

            return true;
        }();
        if (shouldAddModerationElements)
        {
            builder.emplace<TwitchModerationElement>();
        }

        builder.appendTwitchBadges(tags, twitchChannel);

        builder.appendChatterinoBadges(userID);
        builder.appendFfzBadges(twitchChannel, userID);
        builder.appendBttvBadges(userID);
        builder.appendSeventvBadges(userID);

        builder.appendUsername(tags, args);

        TextState textState{.twitchChannel = twitchChannel};

        if (auto optBits = tags.get("bits"))
        {
            textState.hasBits = true;
            textState.bitsLeft = optBits->toInt();
        }

        if (tags.getOrEmpty("msg-id") == "gigantified-emote-message")
        {
            textState.gigantifiedEmote = true;
        }

        // Twitch emotes
        auto twitchSpecials = parseTwitchOccurrences(
            tags, content, static_cast<int>(messageOffset));

        // This runs through all ignored phrases and runs its replacements on content
        processIgnorePhrases(*getSettings()->ignoredMessages.readOnly(),
                             content, twitchSpecials);

        std::ranges::sort(twitchSpecials, [](const auto &a, const auto &b) {
            return a.start < b.start;
        });
        auto uniqueEmotes = std::ranges::unique(
            twitchSpecials, [](const auto &first, const auto &second) {
                return first.start == second.start;
            });
        twitchSpecials.erase(uniqueEmotes.begin(), uniqueEmotes.end());

        if (getSettings()->wrapAsciiArt && isAsciiArt(content))
        {
            builder->flags.set(MessageFlag::AsciiArt);
        }

        // Add the content.
        builder.addWords(content, twitchSpecials, textState);

        QString stylizedUsername =
            stylizeUsername(builder->loginName, builder.message());

        builder->messageText = content;
        builder->searchText = stylizedUsername + " " + builder->localizedName +
                              " " + builder->loginName + ": " + content + " " +
                              builder->searchText;

        if (!args.isReceivedWhisper &&
            tags.getOrEmpty("msg-id") != "announcement" &&
            !builder->flags.has(MessageFlag::Subscription))
        {
            if (thread)
            {
                auto &img = getResources().buttons.replyThreadDark;
                builder
                    .emplace<CircularImageElement>(
                        Image::fromResourcePixmap(img, 0.15), 2, Qt::gray,
                        MessageElementFlag::ReplyButton)
                    ->setLink({Link::ViewThread, thread->rootId()});
            }
            else
            {
                auto &img = getResources().buttons.replyDark;
                builder
                    .emplace<CircularImageElement>(
                        Image::fromResourcePixmap(img, 0.15), 2, Qt::gray,
                        MessageElementFlag::ReplyButton)
                    ->setLink({Link::ReplyToMessage, builder->id});
            }
        }
    }

    // highlights
    HighlightAlert highlight =
        builder.parseHighlights(tags, content, args, channel);
    if (tags.has("historical"))
    {
        highlight.sound.clear();
        highlight.windowAlert = false;
    }

    return {builder.release(), highlight};
}

void MessageBuilder::addEmoji(const EmotePtr &emote)
{
    this->emplace<EmoteElement>(emote, MessageElementFlag::EmojiAll);
}

void MessageBuilder::addTwitchEmote(const EmotePtr &emote, bool trailingSpace,
                                    bool gigantified)
{
    this->emplace<EmoteElement>(emote, MessageElementFlag::Emote,
                                this->textColor_)
        ->setGigantified(gigantified)
        ->setTrailingSpace(trailingSpace);
}

void MessageBuilder::addTextOrEmote(TextState &state, QString string)
{
    if (state.hasBits && this->tryAppendCheermote(state, string))
    {
        // This string was parsed as a cheermote
        return;
    }

    // TODO: Implement ignored emotes
    // Format of ignored emotes:
    // Emote name: "forsenPuke" - if string in ignoredEmotes
    // Will match emote regardless of source (i.e. bttv, ffz)
    // Emote source + name: "bttv:nyanPls"
    if (this->tryAppendEmote(state.twitchChannel, EmoteNameView{string}))
    {
        // Successfully appended an emote
        return;
    }

    // Actually just text
    auto link = linkparser::parse(string);
    auto textColor = this->textColor_;

    if (link)
    {
        this->addLink(*link, string);
        return;
    }

    if (string.startsWith('@'))
    {
        auto match = mentionRegex.match(string);
        // Only treat as @mention if valid username
        if (match.hasMatch())
        {
            QString username = match.captured(1);
            auto originalTextColor = textColor;

            if (state.twitchChannel != nullptr)
            {
                if (auto userColor =
                        state.twitchChannel->getUserColor(username);
                    userColor.isValid())
                {
                    textColor = userColor;
                }
            }

            auto prefixedUsername = '@' + username;
            auto remainder = string.remove(prefixedUsername);
            this->emplace<MentionElement>(prefixedUsername, username,
                                          originalTextColor, textColor)
                ->setTrailingSpace(remainder.isEmpty());

            if (!remainder.isEmpty())
            {
                this->emplace<TextElement>(remainder, MessageElementFlag::Text,
                                           originalTextColor);
            }

            return;
        }
    }

    if (state.twitchChannel != nullptr && getSettings()->findAllUsernames)
    {
        auto match = allUsernamesMentionRegex.match(string);
        QString username = match.captured(1);

        if (match.hasMatch() &&
            state.twitchChannel->accessChatters()->contains(username))
        {
            auto originalTextColor = textColor;

            if (auto userColor = state.twitchChannel->getUserColor(username);
                userColor.isValid())
            {
                textColor = userColor;
            }

            auto remainder = string.remove(username);
            this->emplace<MentionElement>(username, username, originalTextColor,
                                          textColor)
                ->setTrailingSpace(remainder.isEmpty());

            if (!remainder.isEmpty())
            {
                this->emplace<TextElement>(remainder, MessageElementFlag::Text,
                                           originalTextColor);
            }

            return;
        }
    }

    this->appendOrEmplaceText(string, textColor);
}

void MessageBuilder::addTwitchGif(const QString &id, QStringView originalText)
{
    auto original = originalText.toString();
    QString link = u"https://i.giphy.com/" % id % u".webp";
    if (getSettings()->showTwitchGifs)
    {
        ImageSet set{
            Image::fromUrl(
                Url{u"https://media4.giphy.com/media/" % id % u"/100.webp"},
                1.0, {100, 100}),
            Image::fromUrl(
                Url{u"https://media4.giphy.com/media/" % id % u"/200.webp"},
                0.5, {200, 200}),
        };
        this->emplace<LinebreakElement>(MessageElementFlag::TwitchGif);
        this->emplace<TwitchGifElement>(set, original)
            ->setLink(Link{Link::Url, link})
            ->setTooltip(u"<span>" % original.toHtmlEscaped() % u"</span>");
    }
    else
    {
        auto *el = this->emplace<LinkElement>(
            LinkElement::Parsed{
                .lowercase = original,
                .original = original,
            },
            link, MessageElementFlag::Text, MessageColor::Link);

        getApp()->getLinkResolver()->resolve(el->linkInfo());
    }
}

bool MessageBuilder::isEmpty() const
{
    return this->message_->elements.empty();
}

MessageElement &MessageBuilder::back()
{
    assert(!this->isEmpty());
    return *this->message().elements.back();
}

std::unique_ptr<MessageElement> MessageBuilder::releaseBack()
{
    assert(!this->isEmpty());

    auto ptr = std::move(this->message().elements.back());
    this->message().elements.pop_back();
    return ptr;
}

TextElement *MessageBuilder::emplaceSystemTextAndUpdate(const QString &text,
                                                        QString &toUpdate)
{
    toUpdate.append(text + " ");
    return this->emplace<TextElement>(text, MessageElementFlag::Text,
                                      MessageColor::System);
}

void MessageBuilder::parseUsernameColor(Communi::TagsRef tags,
                                        const QString &userID)
{
    const auto *userData = getApp()->getUserData();
    assert(userData != nullptr);

    if (const auto &user = userData->getUser(userID))
    {
        if (user->color)
        {
            this->usernameColor_ = user->color.value();
            this->message().usernameColor = this->usernameColor_;
            return;
        }
    }

    if (const auto color = tags.getOrEmpty("color"); !color.isEmpty())
    {
        this->usernameColor_ = QColor(color);
        this->message().usernameColor = this->usernameColor_;
        return;
    }

    if (getSettings()->colorizeNicknames)
    {
        if (auto userID = tags.get("user-id"))
        {
            this->usernameColor_ = getRandomColor(*userID);
            this->message().usernameColor = this->usernameColor_;
        }
    }
}

void MessageBuilder::parseUsername(const Communi::IrcMessage *ircMessage,
                                   TwitchChannel *twitchChannel,
                                   bool trimSubscriberUsername)
{
    // username
    auto userName = ircMessage->nick();

    if (userName.isEmpty() || trimSubscriberUsername)
    {
        userName = ircMessage->tag("login").toString();
    }

    this->message_->loginName = userName;
    if (twitchChannel != nullptr)
    {
        twitchChannel->setUserColor(userName, this->message_->usernameColor);
    }

    // Update current user color if this is our message
    auto currentUser = getApp()->getAccounts()->twitch.getCurrent();
    if (ircMessage->nick() == currentUser->getUserName())
    {
        currentUser->setColor(this->message_->usernameColor);
    }
}

void MessageBuilder::parseMessageID(Communi::TagsRef tags)
{
    if (auto id = tags.get("id"))
    {
        this->message().id = *id;
    }
}

void MessageBuilder::appendOrEmplaceTextWithUser(
    TwitchChannel *channel, const QString &userID, const QString &userLoginName,
    const QString &userDisplayName, const QString &userColorString,
    const QString &messageText, MessageElementFlags mentionFlags,
    MessageElementFlags textFlags)
{
    const auto *userDataController = getApp()->getUserData();
    assert(userDataController != nullptr);

    auto userColor =
        twitch::getUserColor({
                                 .userLogin = userLoginName,
                                 .userID = userID,
                                 .userDataController = userDataController,
                                 .channelChatters = channel,
                                 .color = QColor::fromString(userColorString),
                             })
            .value_or(MessageColor::System);

    const auto textFragments =
        messageText.split(SPACE_REGEX, Qt::SkipEmptyParts);

    for (const auto &word : textFragments)
    {
        if (word == userDisplayName)
        {
            this->emplace<MentionElement>(userDisplayName, userLoginName,
                                          MessageColor::System, userColor,
                                          mentionFlags)
                ->exhaustiveFlags = true;
            continue;
        }
        this->appendOrEmplaceText(word, MessageColor::System, textFlags)
            ->exhaustiveFlags = true;
    }
}

void MessageBuilder::parseMessageTags(Communi::TagsRef tags,
                                      TwitchChannel *channel, bool hasContent)
{
    const auto [messageType, mirrored] = parseMessageType(tags);

    if (!messageType.isEmpty())
    {
        if (messageType == "highlighted-message")
        {
            this->message().flags.set(MessageFlag::RedeemedHighlight);
        }
        else if (SUB_MESSAGE_TYPES.contains(messageType))
        {
            this->message().flags.set(MessageFlag::Subscription);

            if (channel == nullptr)
            {
                return;
            }

            if (messageType == "sub" || messageType == "resub")
            {
                if (auto optSystemMsg = tags.get("system-msg"))
                {
                    auto messageText = *std::move(optSystemMsg);
                    if (auto tenure = tags.get("msg-param-multimonth-tenure");
                        tenure && tenure->toInt() == 0)
                    {
                        int months =
                            tags.getOrEmpty("msg-param-multimonth-duration")
                                .toInt();
                        if (months > 1)
                        {
                            int tier =
                                tags.getOrEmpty("msg-param-sub-plan").toInt() /
                                1000;
                            messageText =
                                QString("%1 subscribed at Tier %2 for %3 "
                                        "months in advance")
                                    .arg(tags.getOrEmpty("display-name"),
                                         QString::number(tier),
                                         QString::number(months));
                            if (messageType == "resub")
                            {
                                int cumulative =
                                    tags.getOrEmpty(
                                            "msg-param-cumulative-months")
                                        .toInt();
                                messageText +=
                                    QString(", reaching %1 months cumulatively "
                                            "so far!")
                                        .arg(QString::number(cumulative));
                            }
                            else
                            {
                                messageText += "!";
                            }
                        }
                    }

                    messageText = parseTagString(messageText);

                    auto timestampFlags = hasContent ? MessageElementFlags{
                            MessageElementFlag::HeaderTimestamp,
                            MessageElementFlag::SubscriptionHeader,
                        } : MessageElementFlags{};

                    auto textFlags = hasContent ? MessageElementFlags{
                            MessageElementFlag::Text,
                            MessageElementFlag::SubscriptionHeader,
                        } : MessageElementFlags{
                            MessageElementFlag::Text,
                        };

                    auto mentionFlags = hasContent ? MessageElementFlags{
                            MessageElementFlag::Text,
                            MessageElementFlag::Mention,
                            MessageElementFlag::SubscriptionHeader,
                        } : MessageElementFlags{
                            MessageElementFlag::Text,
                            MessageElementFlag::Mention,
                        };

                    this->emplace<TimestampElement>(
                            this->message().timestamp.time(), timestampFlags)
                        ->exhaustiveFlags = true;

                    auto displayName = tags.getOrEmpty("display-name");
                    if (displayName.isEmpty())
                    {
                        displayName = this->message_->loginName;
                    }
                    const auto userID = tags.getOrEmpty("user-id");
                    this->appendOrEmplaceTextWithUser(
                        channel, userID, this->message_->loginName, displayName,
                        tags.getOrEmpty("color"), messageText, mentionFlags,
                        textFlags);

                    if (hasContent)
                    {
                        this
                            ->emplace<LinebreakElement>(MessageElementFlags{
                                MessageElementFlag::SubscriptionHeader,
                            })
                            ->exhaustiveFlags = true;
                    }
                    else
                    {
                        this->message_->messageText = messageText;
                        this->message_->searchText = messageText;

                        // Message doesn't contain any user input, flag it as a system message
                        this->message().flags.set(MessageFlag::System);
                    }
                }
            }
        }
        else if (messageType == "announcement")
        {
            this->message().flags.set(MessageFlag::Announcement);

            if (auto color = tags.get("msg-param-color"))
            {
                this->message().announcementColor =
                    qmagicenum::enumCast<HelixAnnouncementColor>(
                        *color, qmagicenum::CASE_INSENSITIVE)
                        .value_or(HelixAnnouncementColor::Primary);
            }

            this->emplace<TimestampElement>(
                    this->message().timestamp.time(),
                    MessageElementFlags{
                        MessageElementFlag::HeaderTimestamp,
                        MessageElementFlag::AnnouncementHeader,
                    })
                ->exhaustiveFlags = true;

            this->emplace<TextElement>(
                    "Announcement",
                    MessageElementFlags({
                        MessageElementFlag::Text,
                        MessageElementFlag::AnnouncementHeader,
                    }),
                    MessageColor::System, FontStyle::ChatMediumBold)
                ->exhaustiveFlags = true;

            this
                ->emplace<LinebreakElement>(MessageElementFlags{
                    MessageElementFlag::AnnouncementHeader,
                })
                ->exhaustiveFlags = true;
        }
        else if (messageType == "viewermilestone")
        {
            this->message().flags.set(MessageFlag::WatchStreak);

            auto timestampFlags = hasContent ? MessageElementFlags{
                            MessageElementFlag::HeaderTimestamp,
                            MessageElementFlag::WatchStreakHeader,
                        } : MessageElementFlags{};

            auto textFlags = hasContent ? MessageElementFlags{
                            MessageElementFlag::Text,
                            MessageElementFlag::WatchStreakHeader,
                        } : MessageElementFlags{
                            MessageElementFlag::Text,
                        };

            auto mentionFlags = hasContent ? MessageElementFlags{
                            MessageElementFlag::Text,
                            MessageElementFlag::Mention,
                            MessageElementFlag::WatchStreakHeader,
                        } : MessageElementFlags{
                            MessageElementFlag::Text,
                            MessageElementFlag::Mention,
                        };

            this->emplace<TimestampElement>(this->message().timestamp.time(),
                                            timestampFlags)
                ->exhaustiveFlags = true;

            const auto messageText =
                parseTagString(tags.getOrEmpty("system-msg"));

            auto displayName = tags.getOrEmpty("display-name");
            if (displayName.isEmpty())
            {
                displayName = this->message_->loginName;
            }
            const auto userID = tags.getOrEmpty("user-id");
            this->appendOrEmplaceTextWithUser(
                channel, userID, this->message_->loginName, displayName,
                tags.getOrEmpty("color"), messageText, mentionFlags, textFlags);

            if (hasContent)
            {
                this
                    ->emplace<LinebreakElement>(MessageElementFlags{
                        MessageElementFlag::WatchStreakHeader,
                    })
                    ->exhaustiveFlags = true;
            }
            else
            {
                this->message_->messageText = messageText;
                this->message_->searchText = messageText;

                // Message doesn't contain any user input, flag it as a system message
                this->message().flags.set(MessageFlag::System);
            }
        }
        else if (messageType == "modiversary")
        {
            // TODO: Don't label modiversary messages as watch streaks
            this->message().flags.set(MessageFlag::WatchStreak);
        }
        else
        {
            this->message().flags.set(MessageFlag::UncategorizedNotification);
        }
    }

    if (mirrored)
    {
        this->message().flags.set(MessageFlag::SharedMessage);
    }
}

QString MessageBuilder::parseRoomID(Communi::TagsRef tags,
                                    TwitchChannel *twitchChannel)
{
    if (twitchChannel == nullptr)
    {
        return {};
    }

    if (auto optRoomID = tags.get("room-id"))
    {
        const auto &roomID = *optRoomID;
        if (twitchChannel->roomId() != roomID)
        {
            if (twitchChannel->roomId().isEmpty())
            {
                twitchChannel->setRoomId(roomID);
            }
            else
            {
                qCWarning(chatterinoTwitch)
                    << "The room-ID of the received message doesn't match the "
                       "room-ID of the channel - received:"
                    << roomID << "channel:" << twitchChannel->roomId();
            }
        }
        return roomID;
    }

    return {};
}

TwitchChannel *MessageBuilder::parseSharedChatInfo(Communi::TagsRef tags,
                                                   TwitchChannel *twitchChannel)
{
    if (!twitchChannel)
    {
        return twitchChannel;
    }

    if (auto optSourceRoom = tags.get("source-room-id"))
    {
        const auto &sourceRoom = *optSourceRoom;
        if (twitchChannel->roomId() != sourceRoom)
        {
            this->message().flags.set(MessageFlag::SharedMessage);

            auto sourceChan =
                getApp()->getTwitch()->getChannelOrEmptyByID(sourceRoom);
            if (sourceChan && !sourceChan->isEmpty())
            {
                // avoid duplicate pings
                this->message().flags.set(
                    MessageFlag::DoNotTriggerNotification);

                auto *chan = dynamic_cast<TwitchChannel *>(sourceChan.get());
                if (chan)
                {
                    return chan;
                }
            }
        }
    }
    return twitchChannel;
}

void MessageBuilder::parseThread(const QString &messageContent,
                                 Communi::TagsRef tags, const Channel *channel,
                                 const std::shared_ptr<MessageThread> &thread,
                                 const MessagePtr &parent)
{
    if (thread)
    {
        // set references
        this->message().replyThread = thread;
        this->message().replyParent = parent;
        thread->addToThread(std::weak_ptr{this->message_});

        if (thread->subscribed())
        {
            this->message().flags.set(MessageFlag::SubscribedThread);
        }

        // enable reply flag
        this->message().flags.set(MessageFlag::ReplyMessage);

        MessagePtr threadRoot;
        if (!parent)
        {
            threadRoot = thread->root();
        }
        else
        {
            threadRoot = parent;
        }

        QString usernameText =
            stylizeUsername(threadRoot->loginName, *threadRoot);

        this->emplace<ReplyCurveElement>();

        // construct reply elements
        this->emplace<TextElement>(
                "Replying to", MessageElementFlag::RepliedMessage,
                MessageColor::System, FontStyle::ChatMediumSmall)
            ->setLink({Link::ViewThread, thread->rootId()});

        this->emplace<TextElement>(
                "@" + usernameText +
                    (threadRoot->flags.has(MessageFlag::Action) ? "" : ":"),
                MessageElementFlag::RepliedMessage,
                MessageColor::username(threadRoot->usernameColor),
                FontStyle::ChatMediumSmall)
            ->setLink({Link::UserInfo, threadRoot->displayName});

        MessageColor color = MessageColor::Text;
        if (threadRoot->flags.has(MessageFlag::Action))
        {
            color = MessageColor::username(threadRoot->usernameColor);
        }
        this->emplace<SingleLineTextElement>(
                threadRoot->messageText,
                MessageElementFlags({MessageElementFlag::RepliedMessage,
                                     MessageElementFlag::Text}),
                color, FontStyle::ChatMediumSmall)
            ->setLink({Link::ViewThread, thread->rootId()});
    }
    else if (tags.has("reply-parent-msg-id"))
    {
        // Message is a reply but we couldn't find the original message.
        // Render the message using the additional reply tags

        auto replyDisplayName = tags.get("reply-parent-display-name");
        auto replyBody = tags.get("reply-parent-msg-body");

        if (replyDisplayName && replyBody)
        {
            QString body;

            this->emplace<ReplyCurveElement>();
            this->emplace<TextElement>(
                "Replying to", MessageElementFlag::RepliedMessage,
                MessageColor::System, FontStyle::ChatMediumSmall);

            bool ignored = MessageBuilder::isIgnored(
                messageContent, tags.getOrEmpty("reply-parent-user-id"),
                channel);
            if (ignored)
            {
                body = QString("[Blocked user]");
            }
            else
            {
                const auto &name = *replyDisplayName;
                body = parseTagString(*replyBody);

                this->emplace<TextElement>(
                        "@" + name + ":", MessageElementFlag::RepliedMessage,
                        this->textColor_, FontStyle::ChatMediumSmall)
                    ->setLink({Link::UserInfo, name});
            }

            this->emplace<SingleLineTextElement>(
                body,
                MessageElementFlags({MessageElementFlag::RepliedMessage,
                                     MessageElementFlag::Text}),
                this->textColor_, FontStyle::ChatMediumSmall);
        }
    }
}

HighlightAlert MessageBuilder::parseHighlights(Communi::TagsRef tags,
                                               const QString &originalMessage,
                                               const MessageParseArgs &args,
                                               Channel *channel)
{
    if (getSettings()->isBlacklistedUser(this->message().loginName))
    {
        // Do nothing. We ignore highlights from this user.
        return {};
    }

    auto currentUser = getApp()->getAccounts()->twitch.getCurrent();
    auto badges = parseAuthorBadges(tags, this->message().flags);
    auto [highlighted, highlightResult] = getApp()->getHighlights()->check({
        .args = args,
        .twitchBadges = badges,
        .senderName = this->message().loginName,
        .originalMessage = originalMessage,
        .messageFlags = this->message().flags,
        .self = this->message().loginName == currentUser->getUserName(),
        .runContext =
            filters::RunContext{
                .message = this->message(),
                .channel = channel,
            },
    });

    if (!highlighted)
    {
        return {};
    }

    // This message triggered one or more highlights, act upon the highlight result

    this->message().flags.set(MessageFlag::Highlighted);

    this->message().highlightColor = highlightResult.color;

    if (highlightResult.showInMentions)
    {
        this->message().flags.set(MessageFlag::ShowInMentions);
    }

    return {
        .sound = highlightResult.sound,
        .windowAlert = highlightResult.alert,
    };
}

void MessageBuilder::appendChannelName(const Channel *channel)
{
    QString channelName("#" + channel->getName());
    Link link(Link::JumpToChannel, channel->getName());

    this->emplace<TextElement>(channelName, MessageElementFlag::ChannelName,
                               MessageColor::System)
        ->setLink(link);
}

void MessageBuilder::appendUsername(Communi::TagsRef tags,
                                    const MessageParseArgs &args)
{
    auto *app = getApp();

    QString username = this->message_->loginName;
    QString localizedName;

    if (auto optDisplayName = tags.get("display-name"))
    {
        QString displayName = parseTagString(*optDisplayName).trimmed();

        if (QString::compare(displayName, username, Qt::CaseInsensitive) == 0)
        {
            username = displayName;

            this->message().displayName = displayName;
        }
        else
        {
            localizedName = displayName;

            this->message().displayName = username;
            this->message().localizedName = displayName;
        }
    }

    QString usernameText = stylizeUsername(username, this->message());

    if (args.isSentWhisper)
    {
        // TODO(pajlada): Re-implement
        // userDisplayString +=
        // IrcManager::instance().getUser().getUserName();
    }
    else if (args.isReceivedWhisper)
    {
        // Sender username
        this->emplace<TextElement>(usernameText, MessageElementFlag::Username,
                                   MessageColor::username(this->usernameColor_),
                                   FontStyle::ChatMediumBold)
            ->setLink({Link::UserWhisper, this->message().displayName});

        auto currentUser = app->getAccounts()->twitch.getCurrent();

        // Separator
        this->emplace<TextElement>("->", MessageElementFlag::Username,
                                   MessageColor::System, FontStyle::ChatMedium);

        QColor selfColor = currentUser->color();
        MessageColor selfMsgColor = selfColor.isValid()
                                        ? MessageColor::username(selfColor)
                                        : MessageColor::System;

        // Your own username
        this->emplace<TextElement>(currentUser->getUserName() + ":",
                                   MessageElementFlag::Username, selfMsgColor,
                                   FontStyle::ChatMediumBold);
    }
    else
    {
        if (!args.isAction)
        {
            usernameText += ":";
        }

        this->emplace<TextElement>(usernameText, MessageElementFlag::Username,
                                   MessageColor::username(this->usernameColor_),
                                   FontStyle::ChatMediumBold)
            ->setLink({Link::UserInfo, this->message().displayName});
    }
}

Outcome MessageBuilder::tryAppendEmote(TwitchChannel *twitchChannel,
                                       EmoteNameView name)
{
    auto emote = parseEmote(twitchChannel, name);

    if (!emote)
    {
        return Failure;
    }

    if (emote->zeroWidth && getSettings()->enableZeroWidthEmotes &&
        !this->isEmpty())
    {
        // Attempt to merge current zero-width emote into any previous emotes
        auto *asEmote = dynamic_cast<EmoteElement *>(&this->back());
        if (asEmote)
        {
            // Make sure to access asEmote before taking ownership when releasing
            auto baseEmote = asEmote->getEmote();
            // Need to remove EmoteElement and replace with LayeredEmoteElement
            auto baseEmoteElement = this->releaseBack();

            std::vector<LayeredEmoteElement::Emote> layers = {
                {baseEmote, baseEmoteElement->getFlags()},
                {emote, MessageElementFlag::Emote},
            };
            this->emplace<LayeredEmoteElement>(
                std::move(layers),
                baseEmoteElement->getFlags() | MessageElementFlag::Emote,
                this->textColor_);
            return Success;
        }

        auto *asLayered = dynamic_cast<LayeredEmoteElement *>(&this->back());
        if (asLayered)
        {
            asLayered->addEmoteLayer({emote, MessageElementFlag::Emote});
            asLayered->addFlags(MessageElementFlag::Emote);
            return Success;
        }

        // No emote to merge with, just show as regular emote
    }

    this->emplace<EmoteElement>(emote, MessageElementFlag::Emote,
                                this->textColor_);
    return Success;
}

void MessageBuilder::addWords(
    QStringView text,
    const std::vector<TwitchSpecialOccurrence> &twitchSpecials,
    TextState &state)
{
    tokenizeWordsWithEmoji(
        text, twitchSpecials,
        variant::Overloaded{
            [&](TokenizedText tok) {
                this->addTextOrEmote(state, tok.text.toString());
            },
            [&](const TokenizedEmoji &tok) {
                this->addEmoji(tok.emote);
            },
            [&](const TokenizedEmote &tok) {
                this->addTwitchEmote(tok.emote, tok.trailingSpace,
                                     state.gigantifiedEmote && tok.lastEmote);
            },
            [&](const TokenizedGif &gif) {
                this->addTwitchGif(gif.id, gif.originalText);
            },
        });
}

void MessageBuilder::appendTwitchBadges(Communi::TagsRef tags,
                                        TwitchChannel *twitchChannel)
{
    if (twitchChannel == nullptr)
    {
        return;
    }

    auto badges = parseBadgeTag(tags);

    if (this->message().flags.has(MessageFlag::SharedMessage) ||
        (getSettings()->sharedChatAlwaysShowBadge &&
         !twitchChannel->getSharedChatSessionParticipants().empty()))
    {
        const QString sourceId = tags.getOrEmpty("source-room-id");
        QString sourceName;
        QString sourceProfilePicture;
        QString sourceLogin;

        if (sourceId.isEmpty())
        {
            sourceName = "";
        }
        else
        {
            auto twitchUser = getApp()->getTwitchUsers()->resolveID({sourceId});
            sourceProfilePicture = twitchUser->profilePictureUrl;
            sourceLogin = twitchUser->name;

            if (twitchChannel->roomId() == sourceId)
            {
                // We have the source channel open, but we still need to load the profile picture URL
                sourceName = twitchChannel->getName();
            }
            else
            {
                sourceName = twitchUser->displayName;
            }
        }

        this->emplace<BadgeElement>(
            makeSharedChatBadge(sourceName, sourceProfilePicture, sourceLogin),
            MessageElementFlag::BadgeSharedChannel);

        const auto sourceBadges = parseSharedChatBadges(tags);
        const auto appendedBadges = appendSharedChatBadges(
            this, sourceBadges, sourceName, twitchChannel);

        // Dedup mod/vip badges if user is mod/vip in both chats,
        // preferring source channel's badges for the tooltips
        for (const auto &appendedBadge : appendedBadges)
        {
            if (auto b = std::ranges::find(badges, appendedBadge);
                b != badges.end())
            {
                badges.erase(b);
            }
        }
    }

    auto badgeInfos = parseBadgeInfoTag(tags);
    appendBadges(this, badges, badgeInfos, twitchChannel);

    this->message().twitchBadges =
        parseAuthorBadges(tags, this->message().flags);
    this->message().twitchBadgeInfos = std::move(badgeInfos);
}

void MessageBuilder::appendChatterinoBadges(const QString &userID)
{
    if (auto badge = getApp()->getChatterinoBadges()->getBadge({userID}))
    {
        this->emplace<BadgeElement>(*badge,
                                    MessageElementFlag::BadgeChatterino);

        /// e.g. "chatterino:Chatterino Top donator"
        this->message().externalBadges.emplace_back((*badge)->name.string);
    }
}

void MessageBuilder::appendFfzBadges(TwitchChannel *twitchChannel,
                                     const QString &userID)
{
    for (const auto &badge : getApp()->getFfzBadges()->getUserBadges({userID}))
    {
        this->emplace<FfzBadgeElement>(
            badge.emote, MessageElementFlag::BadgeFfz, badge.color);

        /// e.g. "frankerfacez:subwoofer"
        this->message().externalBadges.emplace_back(badge.emote->name.string);
    }

    if (twitchChannel == nullptr)
    {
        return;
    }

    for (const auto &badge : twitchChannel->ffzChannelBadges(userID))
    {
        this->emplace<FfzBadgeElement>(
            badge.emote, MessageElementFlag::BadgeFfz, badge.color);

        /// e.g. "frankerfacez:subwoofer"
        this->message().externalBadges.emplace_back(badge.emote->name.string);
    }
}

void MessageBuilder::appendBttvBadges(const QString &userID)
{
    if (auto badge = getApp()->getBttvBadges()->getBadge({userID}))
    {
        this->emplace<BadgeElement>(*badge, MessageElementFlag::BadgeBttv);

        /// e.g. "betterttv:Pro Subscriber"
        this->message().externalBadges.emplace_back((*badge)->name.string);
    }
}

void MessageBuilder::appendSeventvBadges(const QString &userID)
{
    if (auto badge = getApp()->getSeventvBadges()->getBadge({userID}))
    {
        this->emplace<BadgeElement>(*badge, MessageElementFlag::BadgeSevenTV);

        /// e.g. "7tv:NNYS 2024"
        this->message().externalBadges.emplace_back((*badge)->name.string);
    }
}

Outcome MessageBuilder::tryAppendCheermote(TextState &state,
                                           const QString &string)
{
    if (state.bitsLeft == 0)
    {
        return Failure;
    }

    auto cheerOpt = state.twitchChannel->cheerEmote(string);

    if (!cheerOpt)
    {
        return Failure;
    }

    auto &cheerEmote = *cheerOpt;
    auto match = cheerEmote.regex.match(string);

    if (!match.hasMatch())
    {
        return Failure;
    }

    int cheerValue = match.captured(1).toInt();

    if (getSettings()->stackBits)
    {
        if (state.bitsStacked)
        {
            return Success;
        }
        if (cheerEmote.staticEmote)
        {
            this->emplace<EmoteElement>(cheerEmote.staticEmote,
                                        MessageElementFlag::BitsStatic,
                                        this->textColor_);
        }
        if (cheerEmote.animatedEmote)
        {
            this->emplace<EmoteElement>(cheerEmote.animatedEmote,
                                        MessageElementFlag::BitsAnimated,
                                        this->textColor_);
        }
        if (cheerEmote.color != QColor())
        {
            this->emplace<TextElement>(QString::number(state.bitsLeft),
                                       MessageElementFlag::BitsAmount,
                                       cheerEmote.color);
        }
        state.bitsStacked = true;
        return Success;
    }

    if (state.bitsLeft >= cheerValue)
    {
        state.bitsLeft -= cheerValue;
    }
    else
    {
        QString newString = string;
        newString.chop(QString::number(cheerValue).length());
        newString += QString::number(cheerValue - state.bitsLeft);

        return this->tryAppendCheermote(state, newString);
    }

    if (cheerEmote.staticEmote)
    {
        this->emplace<EmoteElement>(cheerEmote.staticEmote,
                                    MessageElementFlag::BitsStatic,
                                    this->textColor_);
    }
    if (cheerEmote.animatedEmote)
    {
        this->emplace<EmoteElement>(cheerEmote.animatedEmote,
                                    MessageElementFlag::BitsAnimated,
                                    this->textColor_);
    }
    if (cheerEmote.color != QColor())
    {
        this->emplace<TextElement>(match.captured(1),
                                   MessageElementFlag::BitsAmount,
                                   cheerEmote.color);
    }

    return Success;
}

}  // namespace chatterino
