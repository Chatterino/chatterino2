// SPDX-FileCopyrightText: 2018 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#pragma once

#include "common/FlagsEnum.hpp"
#include "messages/ImageSet.hpp"
#include "messages/Link.hpp"
#include "messages/MessageColor.hpp"
#include "providers/links/LinkInfo.hpp"
#include "singletons/Fonts.hpp"

#include <magic_enum/magic_enum.hpp>
#include <pajlada/signals/signalholder.hpp>
#include <QRect>
#include <QString>
#include <QTime>

#include <cstdint>
#include <memory>
#include <vector>

class QJsonObject;

namespace chatterino {
class Channel;
struct MessageLayoutContainer;
class MessageLayoutElement;
struct MessageLayoutContext;

class Image;
using ImagePtr = std::shared_ptr<Image>;

struct Emote;
using EmotePtr = std::shared_ptr<const Emote>;

/** @exposeenum c2.MessageElementFlag [flags] */
enum class MessageElementFlag : int64_t {
    None = 0LL,
    Misc = (1LL << 0),
    Text = (1LL << 1),

    Username = (1LL << 2),
    Timestamp = (1LL << 3),

    EmoteImage = (1LL << 4),
    EmoteText = (1LL << 5),
    Emote = EmoteImage | EmoteText,

    TwitchGif = (1LL << 7),

    ChannelPointReward = (1LL << 8),
    ChannelPointRewardImage = ChannelPointReward | EmoteImage,

    // unused: (1LL << 9),
    // unused: (1LL << 10),

    BitsStatic = (1LL << 11),
    BitsAnimated = (1LL << 12),

    // Slot 0: Twitch
    // - Shared Channel indicator badge
    BadgeSharedChannel = (1LL << 37),

    // Slot 1: Twitch
    // - Staff badge
    // - Admin badge
    // - Global Moderator badge
    BadgeGlobalAuthority = (1LL << 13),

    // Slot 2: Twitch
    // - Predictions badge
    BadgePredictions = (1LL << 14),

    // Slot 3: Twitch
    // - VIP badge
    // - Moderator badge
    // - Lead Moderator badge
    // - Broadcaster badge
    BadgeChannelAuthority = (1LL << 15),

    // Slot 4: Twitch
    // - Subscription badges
    BadgeSubscription = (1LL << 16),

    // Slot 5: Twitch
    // - Turbo badge
    // - Prime badge
    // - Bit badges
    // - Game badges
    BadgeVanity = (1LL << 17),

    // Slot 6: Chatterino
    // - Chatterino developer badge
    // - Chatterino contributor badge
    // - Chatterino donator badge
    // - Chatterino top donator badge
    // - Chatterino special pepe badge
    // - Chatterino gnome badge
    BadgeChatterino = (1LL << 18),

    // Slot 7: 7TV
    // - 7TV Admin
    // - 7TV Dungeon Mistress
    // - 7TV Moderator
    // - 7TV Subscriber
    // - 7TV Translator
    // - 7TV Contributor
    BadgeSevenTV = (1LL << 36),

    // Slot 8: BetterTTV
    // - BetterTTV Pro
    BadgeBttv = (1LL << 6),

    // Slot 9: FrankerFaceZ
    // - FFZ developer badge
    // - FFZ bot badge
    // - FFZ donator badge
    BadgeFfz = (1LL << 19),

    Badges = BadgeGlobalAuthority | BadgePredictions | BadgeChannelAuthority |
        BadgeSubscription | BadgeVanity | BadgeChatterino | BadgeSevenTV |
        BadgeFfz | BadgeSharedChannel | BadgeBttv,

    ChannelName = (1LL << 20),

    BitsAmount = (1LL << 21),

    ModeratorTools = (1LL << 22),

    EmojiImage = (1LL << 23),
    EmojiText = (1LL << 24),
    EmojiAll = EmojiImage | EmojiText,

    AlwaysShow = (1LL << 25),

    // used in the ChannelView class to make the collapse buttons visible if
    // needed
    Collapsed = (1LL << 26),

    // A mention of a username that isn't the author of the message
    Mention = (1LL << 27),

    // Unused = (1LL << 28),

    // used to check if links should be lowercased
    LowercaseLinks = (1LL << 29),
    // Unused = (1LL << 30)
    // Unused: (1LL << 31)

    // for elements of the message reply
    RepliedMessage = (1LL << 32),

    // for the reply button element
    ReplyButton = (1LL << 33),

    // (1LL << 36) is occupied by BadgeSevenTV

    /// The timestamp in the header (i.e. top part of the "Announcement" message)
    HeaderTimestamp = (1LL << 38),

    /// Applied to all elements of the announcement header
    AnnouncementHeader = (1LL << 39),

    /// Applied to all elements of subscription and resubscription headers
    SubscriptionHeader = (1LL << 40),

    /// Applied to all elements of watch streak headers
    WatchStreakHeader = (1LL << 41),

    Default = Timestamp | Badges | Username | BitsStatic | EmoteImage |
        BitsAmount | Text | AlwaysShow,
};
using MessageElementFlags = FlagsEnum<MessageElementFlag>;

class MessageElement
{
public:
    virtual ~MessageElement();

    MessageElement(const MessageElement &) = delete;
    MessageElement &operator=(const MessageElement &) = delete;

    MessageElement(MessageElement &&) = delete;
    MessageElement &operator=(MessageElement &&) = delete;

    virtual MessageElement *setLink(const Link &link);
    MessageElement *setTooltip(const QString &tooltip);

    MessageElement *setTrailingSpace(bool value);
    const QString &getTooltip() const;

    virtual Link getLink() const;
    bool hasTrailingSpace() const;
    MessageElementFlags getFlags() const;
    void addFlags(MessageElementFlags flags);

    virtual void addToContainer(MessageLayoutContainer &container,
                                const MessageLayoutContext &ctx) = 0;

    virtual QJsonObject toJson() const;

    /// The type name for this message element. Used for Lua plugins.
    ///
    /// This must be unique per element. It should return the static `TYPE`
    /// member.
    virtual std::string_view type() const = 0;

    /// Creates a new identical message element.
    virtual std::unique_ptr<MessageElement> clone() const = 0;

    /// When this element is added to a container, this decides whether the flag check
    /// should require the context flags to contain all flags of this element (true), as opposed
    /// to the context flag containing at least one of the flags of this element (false).
    bool exhaustiveFlags = false;

protected:
    MessageElement(MessageElementFlags flags);
    bool trailingSpace = true;

    /// Copy MessageElement private data from `source` to this MessageElement
    void cloneFrom(const MessageElement &source);

    /// Checks if the given flags from the layout context matches the flags of this element.
    ///
    /// Takes `exhaustiveFlags` into consideration.
    bool matchesFlags(MessageElementFlags contextFlags) const;

private:
    Link link_;
    QString tooltip_;
    MessageElementFlags flags_;
};

// contains a simple image
class ImageElement : public MessageElement
{
public:
    static constexpr std::string_view TYPE = "image";

    ImageElement(ImagePtr image, MessageElementFlags flags);

    void addToContainer(MessageLayoutContainer &container,
                        const MessageLayoutContext &ctx) override;

    ImagePtr image() const;

    QJsonObject toJson() const override;
    std::string_view type() const override;

    std::unique_ptr<MessageElement> clone() const override;

private:
    ImagePtr image_;
};

// contains a image with a circular background color
class CircularImageElement : public MessageElement
{
public:
    static constexpr std::string_view TYPE = "circular-image";

    CircularImageElement(ImagePtr image, int padding, QColor background,
                         MessageElementFlags flags);

    void addToContainer(MessageLayoutContainer &container,
                        const MessageLayoutContext &ctx) override;

    QJsonObject toJson() const override;
    std::string_view type() const override;
    std::unique_ptr<MessageElement> clone() const override;

    ImagePtr image() const
    {
        return this->image_;
    }

    int padding() const
    {
        return this->padding_;
    }
    QColor background() const
    {
        return this->background_;
    }

private:
    ImagePtr image_;
    int padding_;
    QColor background_;
};

// contains a text, it will split it into words
class TextElement : public MessageElement
{
protected:
    struct CloneConstructorTag {};

public:
    static constexpr std::string_view TYPE = "text";

    TextElement(const QString &text, MessageElementFlags flags,
                const MessageColor &color = MessageColor::Text,
                FontStyle style = FontStyle::ChatMedium);

    /// This is intended only for cloning the element.
    TextElement(TextElement::CloneConstructorTag, QStringList words,
                MessageElementFlags flags,
                const MessageColor &color = MessageColor::Text,
                FontStyle style = FontStyle::ChatMedium);

    ~TextElement() override = default;

    void addToContainer(MessageLayoutContainer &container,
                        const MessageLayoutContext &ctx) override;

    QJsonObject toJson() const override;
    std::string_view type() const override;
    std::unique_ptr<MessageElement> clone() const override;

    const MessageColor &color() const noexcept;
    FontStyle fontStyle() const noexcept;

    void appendText(QStringView text);
    void appendText(const QString &text);

    QStringList words() const
    {
        return this->words_;
    }

protected:
    QStringList words_;

    MessageColor color_;
    FontStyle style_;
};

// contains a text that will be truncated to one line
class SingleLineTextElement : public MessageElement
{
    struct CloneConstructorTag {};

public:
    static constexpr std::string_view TYPE = "single-line-text";

    SingleLineTextElement(const QString &text, MessageElementFlags flags,
                          const MessageColor &color = MessageColor::Text,
                          FontStyle style = FontStyle::ChatMedium);

    /// This is intended only for cloning the element.
    SingleLineTextElement(SingleLineTextElement::CloneConstructorTag,
                          QStringList words, MessageElementFlags flags,
                          const MessageColor &color = MessageColor::Text,
                          FontStyle style = FontStyle::ChatMedium);

    ~SingleLineTextElement() override = default;

    void addToContainer(MessageLayoutContainer &container,
                        const MessageLayoutContext &ctx) override;

    QJsonObject toJson() const override;
    std::string_view type() const override;
    std::unique_ptr<MessageElement> clone() const override;

    const MessageColor &color() const
    {
        return this->color_;
    }
    FontStyle fontStyle() const
    {
        return this->style_;
    }
    QStringList words() const
    {
        return this->words_;
    }

private:
    MessageColor color_;
    FontStyle style_;

    QStringList words_;
};

class LinkElement : public TextElement
{
public:
    static constexpr std::string_view TYPE = "link";

    struct Parsed {
        QString lowercase;
        QString original;
    };

    /// @param parsed The link as it appeared in the message
    /// @param fullUrl A full URL (notably with a protocol)
    LinkElement(const Parsed &parsed, const QString &fullUrl,
                MessageElementFlags flags,
                const MessageColor &color = MessageColor::Text,
                FontStyle style = FontStyle::ChatMedium);

    /// This is intended only for cloning the element.
    LinkElement(TextElement::CloneConstructorTag, QStringList lowercase,
                QStringList original, const QString &fullUrl,
                MessageElementFlags flags,
                const MessageColor &color = MessageColor::Text,
                FontStyle style = FontStyle::ChatMedium);

    ~LinkElement() override = default;
    LinkElement(const LinkElement &) = delete;
    LinkElement(LinkElement &&) = delete;
    LinkElement &operator=(const LinkElement &) = delete;
    LinkElement &operator=(LinkElement &&) = delete;

    void addToContainer(MessageLayoutContainer &container,
                        const MessageLayoutContext &ctx) override;

    Link getLink() const override;

    [[nodiscard]] LinkInfo *linkInfo()
    {
        return &this->linkInfo_;
    }

    QStringList lowercase() const
    {
        return this->lowercase_;
    }
    QStringList original() const
    {
        return this->original_;
    }

    QJsonObject toJson() const override;
    std::string_view type() const override;
    std::unique_ptr<MessageElement> clone() const override;

private:
    LinkInfo linkInfo_;
    // these are implicitly shared
    QStringList lowercase_;
    QStringList original_;
};

/**
 * @brief Contains a username mention.
 *
 * Examples of mentions:
 *                      V
 * 13:37 pajlada: hello @forsen
 *
 *                                           V       V
 * 13:37 The moderators of this channel are: forsen, nuuls
 */
class MentionElement : public TextElement
{
public:
    static constexpr std::string_view TYPE = "mention";

    explicit MentionElement(
        const QString &displayName, QString loginName_,
        const MessageColor &fallbackColor_, const MessageColor &userColor_,
        MessageElementFlags messageFlags = MessageElementFlags{
            MessageElementFlag::Text, MessageElementFlag::Mention});

    /// This is intended only for cloning the element.
    explicit MentionElement(TextElement::CloneConstructorTag, QStringList words,
                            QString loginName_,
                            const MessageColor &fallbackColor_,
                            const MessageColor &userColor_,
                            MessageElementFlags messageFlags);
    /// Deprioritized ctor allowing us to pass through a potentially invalid userColor_
    ///
    /// If the userColor_ is invalid, we fall back to the fallbackColor_
    template <typename = void>
    explicit MentionElement(const QString &displayName, QString loginName_,
                            const MessageColor &fallbackColor_,
                            QColor userColor_);
    ~MentionElement() override = default;
    MentionElement(const MentionElement &) = delete;
    MentionElement(MentionElement &&) = delete;
    MentionElement &operator=(const MentionElement &) = delete;
    MentionElement &operator=(MentionElement &&) = delete;

    void addToContainer(MessageLayoutContainer &container,
                        const MessageLayoutContext &ctx) override;

    MessageElement *setLink(const Link &link) override;
    Link getLink() const override;

    const MessageColor &fallbackColor() const
    {
        return this->fallbackColor_;
    }
    const MessageColor &userColor() const
    {
        return this->userColor_;
    }
    QString userLoginName() const
    {
        return this->userLoginName_;
    }

    QJsonObject toJson() const override;
    std::string_view type() const override;
    std::unique_ptr<MessageElement> clone() const override;

private:
    /**
     * The color of the element in case the "Colorize @usernames" is disabled
     **/
    MessageColor fallbackColor_;

    /**
     * The color of the element in case the "Colorize @usernames" is enabled
     **/
    MessageColor userColor_;

    QString userLoginName_;
};

// contains emote data and will pick the emote based on :
//   a) are images for the emote type enabled
//   b) which size it wants
class EmoteElement : public MessageElement
{
public:
    static constexpr std::string_view TYPE = "emote";

    EmoteElement(const EmotePtr &data, MessageElementFlags flags_,
                 const MessageColor &textElementColor = MessageColor::Text);

    void addToContainer(MessageLayoutContainer &container,
                        const MessageLayoutContext &ctx) override;
    EmotePtr getEmote() const;

    EmoteElement *setGigantified(bool gigantified);

    QJsonObject toJson() const override;
    std::string_view type() const override;
    std::unique_ptr<MessageElement> clone() const override;

protected:
    virtual MessageLayoutElement *makeImageLayoutElement(const ImagePtr &image,
                                                         QSizeF size);

private:
    void ensureText(bool asFallback);

    std::unique_ptr<TextElement> textElement_;
    MessageColor textColor_;
    bool usingFallbackColor_ = false;
    bool gigantified_ = false;

    EmotePtr emote_;
};

// A LayeredEmoteElement represents multiple Emotes layered on top of each other.
// This class takes care of rendering animated and non-animated emotes in the
// correct order and aligning them in the right way.
class LayeredEmoteElement : public MessageElement
{
public:
    static constexpr std::string_view TYPE = "layered-emote";

    struct Emote {
        EmotePtr ptr;
        MessageElementFlags flags;
    };

    LayeredEmoteElement(
        std::vector<Emote> &&emotes, MessageElementFlags flags,
        const MessageColor &textElementColor = MessageColor::Text);

    void addEmoteLayer(const Emote &emote);

    void addToContainer(MessageLayoutContainer &container,
                        const MessageLayoutContext &ctx) override;

    // Returns a concatenation of each emote layer's cleaned copy string
    QString getCleanCopyString() const;
    const std::vector<Emote> &getEmotes() const;
    std::vector<Emote> getUniqueEmotes() const;
    const std::vector<QString> &getEmoteTooltips() const;

    QJsonObject toJson() const override;
    std::string_view type() const override;
    std::unique_ptr<MessageElement> clone() const override;

private:
    MessageLayoutElement *makeImageLayoutElement(
        const std::vector<ImagePtr> &image, const std::vector<QSizeF> &sizes,
        QSizeF largestSize);

    QString getCopyString() const;
    void updateTooltips();
    std::vector<ImagePtr> getLoadedImages(float scale);

    std::vector<Emote> emotes_;
    std::vector<QString> emoteTooltips_;

    std::unique_ptr<TextElement> textElement_;
    MessageColor textElementColor_;
};

class BadgeElement : public MessageElement
{
public:
    static constexpr std::string_view TYPE = "badge";

    BadgeElement(const EmotePtr &data, MessageElementFlags flags_);

    void addToContainer(MessageLayoutContainer &container,
                        const MessageLayoutContext &ctx) override;

    EmotePtr getEmote() const;

    QJsonObject toJson() const override;
    std::string_view type() const override;
    std::unique_ptr<MessageElement> clone() const override;

protected:
    virtual MessageLayoutElement *makeImageLayoutElement(const ImagePtr &image,
                                                         QSizeF size);

private:
    EmotePtr emote_;
};

class ModBadgeElement : public BadgeElement
{
public:
    static constexpr std::string_view TYPE = "mod-badge";

    ModBadgeElement(const EmotePtr &data, MessageElementFlags flags_);

    QJsonObject toJson() const override;
    std::string_view type() const override;
    std::unique_ptr<MessageElement> clone() const override;

protected:
    MessageLayoutElement *makeImageLayoutElement(const ImagePtr &image,
                                                 QSizeF size) override;
};

class VipBadgeElement : public BadgeElement
{
public:
    static constexpr std::string_view TYPE = "vip-badge";

    VipBadgeElement(const EmotePtr &data, MessageElementFlags flags_);

    QJsonObject toJson() const override;
    std::string_view type() const override;
    std::unique_ptr<MessageElement> clone() const override;

protected:
    MessageLayoutElement *makeImageLayoutElement(const ImagePtr &image,
                                                 QSizeF size) override;
};

class FfzBadgeElement : public BadgeElement
{
public:
    static constexpr std::string_view TYPE = "ffz-badge";

    FfzBadgeElement(const EmotePtr &data, MessageElementFlags flags_,
                    QColor color_);

    QJsonObject toJson() const override;
    std::string_view type() const override;
    std::unique_ptr<MessageElement> clone() const override;

protected:
    MessageLayoutElement *makeImageLayoutElement(const ImagePtr &image,
                                                 QSizeF size) override;
    const QColor color;
};

// contains a text, formated depending on the preferences
class TimestampElement : public MessageElement
{
protected:
    struct CloneConstructorTag {};

public:
    static constexpr std::string_view TYPE = "timestamp";

    TimestampElement();
    TimestampElement(QTime time_);
    TimestampElement(QTime time_, MessageElementFlags extraFlags);
    /// This is intended only for cloning the element.
    TimestampElement(TimestampElement::CloneConstructorTag, QTime time_,
                     MessageElementFlags flags);
    ~TimestampElement() override = default;

    void addToContainer(MessageLayoutContainer &container,
                        const MessageLayoutContext &ctx) override;

    TextElement *formatTime(const QTime &time);
    MessageElement *setLink(const Link &link) override;

    QTime time() const
    {
        return this->time_;
    }

    QJsonObject toJson() const override;
    std::string_view type() const override;
    std::unique_ptr<MessageElement> clone() const override;

private:
    QTime time_;
    std::unique_ptr<TextElement> element_;
    QString format_;
};

// adds all the custom moderation buttons, adds a variable amount of items
// depending on settings fourtf: implement
class TwitchModerationElement : public MessageElement
{
public:
    static constexpr std::string_view TYPE = "twitch-moderation";

    TwitchModerationElement();

    TwitchModerationElement(std::weak_ptr<Channel> channel,
                            bool authorIsModerator, bool authorIsBroadcaster);

    void addToContainer(MessageLayoutContainer &container,
                        const MessageLayoutContext &ctx) override;

    QJsonObject toJson() const override;
    std::string_view type() const override;
    std::unique_ptr<MessageElement> clone() const override;

private:
    /// Returns true if moderation buttons should be shown for the author:
    /// never for the broadcaster, and for moderators only if we're the
    /// broadcaster. If no permission info is available, this returns true.
    bool canModerateAuthor() const;

    bool hasPermissionInfo_ = false;
    std::weak_ptr<Channel> channel_;
    bool authorIsModerator_ = false;
    bool authorIsBroadcaster_ = false;
};

// Forces a linebreak
class LinebreakElement : public MessageElement
{
public:
    static constexpr std::string_view TYPE = "linebreak";

    LinebreakElement(MessageElementFlags flags);

    void addToContainer(MessageLayoutContainer &container,
                        const MessageLayoutContext &ctx) override;

    QJsonObject toJson() const override;
    std::string_view type() const override;
    std::unique_ptr<MessageElement> clone() const override;
};

// Image element which will pick the quality of the image based on ui scale
class ScalingImageElement : public MessageElement
{
public:
    static constexpr std::string_view TYPE = "scaling-image";

    ScalingImageElement(ImageSet images, MessageElementFlags flags,
                        QString copyText = {});

    void addToContainer(MessageLayoutContainer &container,
                        const MessageLayoutContext &ctx) override;

    const ImageSet &images() const;
    const QString &copyText() const;

    QJsonObject toJson() const override;
    std::string_view type() const override;
    std::unique_ptr<MessageElement> clone() const override;

private:
    ImageSet images_;
    QString copyText_;
};

class TwitchGifElement : public ScalingImageElement
{
public:
    TwitchGifElement(ImageSet images, QString copyText);

    void addToContainer(MessageLayoutContainer &container,
                        const MessageLayoutContext &ctx) override;

    std::unique_ptr<MessageElement> clone() const override;
};

class ReplyCurveElement : public MessageElement
{
public:
    static constexpr std::string_view TYPE = "reply-curve";

    ReplyCurveElement();

    void addToContainer(MessageLayoutContainer &container,
                        const MessageLayoutContext &ctx) override;

    QJsonObject toJson() const override;
    std::string_view type() const override;
    std::unique_ptr<MessageElement> clone() const override;
};

}  // namespace chatterino

template <>
struct magic_enum::customize::enum_range<chatterino::MessageElementFlag> {
    static constexpr bool is_flags = true;  // NOLINT(readability-identifier-*)
};
