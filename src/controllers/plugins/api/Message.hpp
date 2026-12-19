// SPDX-FileCopyrightText: 2025 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#pragma once
#ifdef CHATTERINO_HAVE_PLUGINS
#    include "messages/Link.hpp"
#    include "messages/Message.hpp"

#    include <sol/forward.hpp>

#    include <cstdint>

namespace chatterino::lua::api::message {

/* @lua-fragment

---@class c2.MessageElementBase
---@field flags c2.MessageElementFlag The element's flags
---@field tooltip string The tooltip (if any)
---@field trailing_space boolean Whether to add a trailing space after the element
---@field exhaustive_flags boolean Whether the element checks all of its flags for existence when performing a layout
---@field link c2.Link An action when clicking on this element. Mention and Link elements don't support this. They manage the link themselves.
c2.MessageElementBase = {}
-- ^^^ this is kinda fake - this table doesn't exist in Lua, we only declare it to add methods

--- Returns the pretty-printed JSON representation of the element.
--- This is meant for debugging and is subject to change.
function c2.MessageElementBase:to_json() end

--- Add flags to this element
---
---@param flags c2.MessageElementFlag
function c2.MessageElementBase:add_flags(flags) end

---A base table to initialize a new message element
---@class MessageElementInitBase
---@field tooltip? string Tooltip text
---@field trailing_space? boolean Whether to add a trailing space after the element (default: true)
---@field link? c2.Link An action when clicking on this element. Mention and Link elements don't support this. They manage the link themselves.
---@field exhaustive_flags? boolean Whether this message should only be laid out if all its flags exist in the message layout context.

---@class c2.TextElement : c2.MessageElementBase
---@field type "text"
---@field words string[] The words of this element
---@field color string The color of the text
---@field style c2.FontStyle The font style of the text

---A table to initialize a new message text element
---@class TextElementInit : MessageElementInitBase
---@field type "text" The type of the element
---@field text string The text of this element
---@field flags? c2.MessageElementFlag Message element flags (see `c2.MessageElementFlags`)
---@field color? MessageColor The color of the text
---@field style? c2.FontStyle The font style of the text

---@class c2.SingleLineTextElement : c2.MessageElementBase
---@field type "single-line-text"
---@field words string[] The words of this element
---@field color string The color of the text
---@field style c2.FontStyle The font style of the text

---A table to initialize a new message single-line text element
---@class SingleLineTextElementInit : MessageElementInitBase
---@field type "single-line-text" The type of the element
---@field text string The text of this element
---@field flags? c2.MessageElementFlag Message element flags (see `c2.MessageElementFlags`)
---@field color? MessageColor The color of the text
---@field style? c2.FontStyle The font style of the text

---@class c2.MentionElement : c2.TextElement
---@field type "mention"
---@field login_name string The login name of the mentioned user
---@field fallback_color MessageColor The color of the element in case the "Colorize @usernames" is disabled
---@field user_color MessageColor The color of the element in case the "Colorize @usernames" is enabled

---A table to initialize a new mention element
---@class MentionElementInit : MessageElementInitBase
---@field type "mention" The type of the element
---@field display_name string The display name of the mentioned user
---@field login_name string The login name of the mentioned user
---@field fallback_color MessageColor The color of the element in case the "Colorize @usernames" is disabled
---@field user_color MessageColor The color of the element in case the "Colorize @usernames" is enabled

---@class c2.TimestampElement : c2.MessageElementBase
---@field type "timestamp"
---@field time number The time of the timestamp (in milliseconds since epoch).

---A table to initialize a new timestamp element
---@class TimestampElementInit : MessageElementInitBase
---@field type "timestamp" The type of the element
---@field time number? The time of the timestamp (in milliseconds since epoch). If not provided, the current time is used.

---@class c2.TwitchModerationElement : c2.MessageElementBase
---@field type "twitch-moderation"

---A table to initialize a new Twitch moderation element (all the custom moderation buttons)
---@class TwitchModerationElementInit : MessageElementInitBase
---@field type "twitch-moderation" The type of the element

---@class c2.LinebreakElement : c2.MessageElementBase
---@field type "linebreak"

---A table to initialize a new linebreak element
---@class LinebreakElementInit : MessageElementInitBase
---@field type "linebreak" The type of the element
---@field flags? c2.MessageElementFlag Message element flags (see `c2.MessageElementFlags`)

---@class c2.ReplyCurveElement : c2.MessageElementBase
---@field type "reply-curve"

---A table to initialize a new reply curve element
---@class ReplyCurveElementInit : MessageElementInitBase
---@field type "reply-curve" The type of the element

---@class c2.LinkElement : c2.TextElement
---@field type "link"

---@class c2.EmoteElement : c2.MessageElementBase
---@field type "emote"
---@field emote c2.Emote The displayed emote.
---@field text_element_color MessageColor Color of the text element if this emote is not displayed.
---@field gigantified boolean Whether the emote should be displayed larger than it would normally appear.

---A table to initialize a new emote element
---@class EmoteElementInit : MessageElementInitBase
---@field type "emote"
---@field emote c2.Emote The displayed emote.
---@field flags c2.MessageElementFlag Message element flags (see `c2.MessageElementFlags`). These should be non-zero.
---@field text_element_color MessageColor? Color of the text element if this emote is not displayed.
---@field gigantified boolean? Whether the emote should be displayed larger than it would normally appear.

---An element showing multiple emotes stacked on top of each other. Used for zero-width emotes.
---@class c2.LayeredEmoteElement : c2.MessageElementBase
---@field type "layered-emote"
---@field emotes {emote: c2.Emote, flags: c2.MessageElementFlag}[] Emotes stacked in this element.
---@field text_element_color MessageColor Color of the text element if an emote is not displayed.

---A table to initialize a new layered emote element
---@class LayeredEmoteElementInit : MessageElementInitBase
---@field type "layered-emote"
---@field emotes {emote: c2.Emote, flags: c2.MessageElementFlag}[] Emotes stacked in this element.
---@field flags c2.MessageElementFlag Message element flags (see `c2.MessageElementFlags`). These should be non-zero.
---@field text_element_color MessageColor? Color of the text element if an emote is not displayed.

---An element showing a single image.
---@class c2.ImageElement : c2.MessageElementBase
---@field type "image"
---@field image c2.Image The image of this element.

---A table to initialize a new image element
---@class ImageElementInit : MessageElementInitBase
---@field type "image"
---@field image c2.Image The image to show.
---@field flags c2.MessageElementFlag Message element flags (see `c2.MessageElementFlags`). These should be non-zero.

---An element showing an image with a circular background color.
---@class c2.CircularImageElement : c2.MessageElementBase
---@field type "circular-image"
---@field image c2.Image The image of this element.
---@field padding integer The padding around the image.
---@field background string The background color.

---A table to initialize a new image element
---@class CircularImageElementInit : MessageElementInitBase
---@field type "circular-image"
---@field image c2.Image The image to show.
---@field padding integer The padding around the image.
---@field background string The color of the background.
---@field flags c2.MessageElementFlag Message element flags (see `c2.MessageElementFlags`). These should be non-zero.

---An element that automatically picks the quality of the image based on the UI scale.
---@class c2.ScalingImageElement : c2.MessageElementBase
---@field type "scaling-image"
---@field images c2.ImageSet The available images.

---A table to initialize a new image element
---@class ScalingImageElementInit : MessageElementInitBase
---@field type "scaling-image"
---@field images c2.ImageSet The images to show.
---@field flags c2.MessageElementFlag Message element flags (see `c2.MessageElementFlags`). These should be non-zero.

---An element that shows an emote as a badge. Internally, badges are emotes, hence this holds an emote.
---@class c2.BadgeElement : c2.MessageElementBase
---@field type "badge"
---@field emote c2.Emote The emote to show as a badge.

---A table to initialize a new badge element
---@class BadgeElementInit : MessageElementInitBase
---@field type "badge"
---@field emote c2.Emote The emote to show as a badge.
---@field flags c2.MessageElementFlag Message element flags (see `c2.MessageElementFlags`). These should be non-zero.

---An element showing a mod badge with the background being filled green.
---@class c2.ModBadgeElement : c2.BadgeElement
---@field type "mod-badge"

---A table to initialize a new mod element
---@class ModBadgeElementInit : MessageElementInitBase
---@field type "mod-badge"
---@field emote c2.Emote The emote to show as a badge.
---@field flags c2.MessageElementFlag Message element flags (see `c2.MessageElementFlags`). These should be non-zero.

---An element showing a VIP badge.
---@class c2.VipBadgeElement : c2.BadgeElement
---@field type "vip-badge"

---A table to initialize a new VIP element
---@class VipBadgeElementInit : MessageElementInitBase
---@field type "vip-badge"
---@field emote c2.Emote The emote to show as a badge.
---@field flags c2.MessageElementFlag Message element flags (see `c2.MessageElementFlags`). These should be non-zero.

---An element showing a badge with a custom background color.
---@class c2.FfzBadgeElement : c2.BadgeElement
---@field type "ffz-badge"
---@field color string The background color of this badge.

---A table to initialize a new ffz badge element
---@class FfzBadgeElementInit : MessageElementInitBase
---@field type "ffz-badge"
---@field emote c2.Emote The emote to show as a badge.
---@field flags c2.MessageElementFlag Message element flags (see `c2.MessageElementFlags`). These should be non-zero.
---@field color string The background color of this badge.

---@alias MessageElement c2.TextElement|c2.SingleLineTextElement|c2.MentionElement|c2.TimestampElement|c2.TwitchModerationElement|c2.LinebreakElement|c2.ReplyCurveElement|c2.LinkElement|c2.EmoteElement|c2.LayeredEmoteElement|c2.ImageElement|c2.CircularImageElement|c2.ScalingImageElement|c2.BadgeElement|c2.ModBadgeElement|c2.VipBadgeElement|c2.FfzBadgeElement
---@alias MessageElementInit TextElementInit|SingleLineTextElementInit|MentionElementInit|TimestampElementInit|TwitchModerationElementInit|LinebreakElementInit|ReplyCurveElementInit|EmoteElementInit|LayeredEmoteElementInit|ImageElementInit|CircularImageElementInit|ScalingImageElementInit|BadgeElementInit|ModBadgeElementInit|VipBadgeElementInit|FfzBadgeElementInit

---A chat message
---@class c2.Message
---@field flags c2.MessageFlag The message's flags
---@field id string The message ID
---@field search_text string Text to check when searching for messages
---@field message_text string Text content of this message (used for filters for example)
---@field login_name string The login name of the sender
---@field display_name string The dispay name of the sender
---@field localized_name string The localized name of the sender (this is used for CJK names, otherwise it's empty)
---@field user_id string The ID of the sender
---@field channel_name string The name of the channel this message appeared in
---@field username_color string The color of the username
---@field timestamp number The message timestamp (in milliseconds since epoch)
---@field highlight_color string The color of the highlight or empty
---@field frozen boolean If this is set, Lua plugins can't modify this message (as it's visible to the user).
c2.Message = {}

--- The elements this message is made up of
---
---@return MessageElement[] elements
function c2.Message:elements() end

--- Add an element to this message.
--- If given a MessageElement, it will be cloned before being added.
---
---@param elem (MessageElement|MessageElementInit) The element to add
function c2.Message:append_element(elem) end

---Returns an identical, non-frozen message, independent from this one.
---@return c2.Message
function c2.Message:clone() end

---A table to initialize a new message
---@class MessageInit
---@field flags? c2.MessageFlag Message flags (see `c2.MessageFlags`)
---@field id? string The (ideally unique) message ID
---@field search_text? string Text to that is compared when searching for messages
---@field message_text? string The message text (used for filters for example)
---@field login_name? string The login name of the sender
---@field display_name? string The display name of the sender
---@field localized_name? string The localized name of the sender (this is used for CJK names, otherwise it's empty)
---@field user_id? string The ID of the user who sent the message
---@field channel_name? string The name of the channel this message appeared in
---@field username_color? string The color of the username
---@field timestamp? number The message timestamp (in milliseconds since epoch)
---@field highlight_color? string|nil The color of the highlight (if any)
---@field elements? (MessageElementInit|MessageElement)[] The elements of the message

---@alias MessageColor "text"|"link"|"system"|string A color for a text element - "text", "link", and "system" are special values that take the current theme into account. Colors prefixed with "username:" (e.g. "username:#ff0000") are the color of a user's username, so they might look different in chat if "Readable username colors" is enabled

--- Creates a new message
---
---@param init MessageInit The message initialization table
---@return c2.Message msg The new message
function c2.Message.new(init) end
*/

/** @lua@alias c2.Link { type: c2.LinkType, value: string } A link on a message element. */

// We only want certain links to be usable
// Note: code dependant on this needs these values to be meaningful `Link::Type`s
/** @exposeenum c2.LinkType */
enum class ExposedLinkType : std::uint8_t {
    Url = Link::Type::Url,
    UserInfo = Link::Type::UserInfo,
    UserAction = Link::Type::UserAction,  // run a command/send message
    JumpToChannel = Link::Type::JumpToChannel,
    CopyToClipboard = Link::Type::CopyToClipboard,
    JumpToMessage = Link::Type::JumpToMessage,
    InsertText = Link::Type::InsertText,
};

/**
 * @includefile singletons/Fonts.hpp 
 * @includefile messages/MessageElement.hpp
 * @includefile messages/MessageFlag.hpp
 * @includefile common/enums/MessageContext.hpp
 */

struct ElementRef {
    ElementRef() = default;
    ElementRef(std::shared_ptr<Message> msg, size_t index)
        : msg(std::move(msg))
        , index(index)
    {
    }

    MessageElement *element() const;

    const MessageElement *constElement() const;

    MessageElement &ref() const;
    const MessageElement &cref() const;

    /// Cast this element to `T`. Otherwise nullopt is returned.
    /// Use `.map()` to access the content.
    template <typename T>
    sol::optional<T &> as() const;

    /// Cast this element to `const T`. Otherwise nullopt is returned.
    /// Use `.map()` to access the content.
    template <typename T>
    sol::optional<const T &> asConst() const;

    template <typename T>
    bool is() const;

    /// Visit this element by dynamic casting
    template <typename... T>
    auto visit(auto &&...cb) const;

    bool operator==(const ElementRef &rhs) const;

    std::shared_ptr<Message> msg;
    size_t index = 0;

private:
    template <bool Const>
    decltype(auto) maybeConstElement() const;

    /// Run one callback
    ///
    /// This is called recursively.
    /// If the callback returns something, we return an `optional<T>` otherwise
    /// we return `void`.
    template <typename TReturn, typename T, typename... Rest>
    auto visitOne(auto &&cb, auto &&...rest) const
        -> std::conditional_t<std::is_void_v<TReturn>, void,
                              sol::optional<TReturn>>;
};

/// Creates the c2.Message user type
void createUserType(sol::table &c2);

}  // namespace chatterino::lua::api::message

#endif
