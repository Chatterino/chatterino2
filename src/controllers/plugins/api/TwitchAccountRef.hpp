// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#pragma once
#ifdef CHATTERINO_HAVE_PLUGINS

#    include "providers/twitch/TwitchAccount.hpp"

#    include <QString>
#    include <sol/forward.hpp>

#    include <memory>
#    include <optional>

namespace chatterino::lua {
class ThisPluginState;
}  // namespace chatterino::lua

namespace chatterino::lua::api {
// NOLINTBEGIN(readability-identifier-naming)

// /**
//  *
//  */

/* @lua-fragment
---@class c2.TwitchAccount
c2.TwitchAccount = {}

*/
struct TwitchAccountRef {
public:
    TwitchAccountRef(std::weak_ptr<TwitchAccount> account);

    /**
     * Returns true if the account this object points to is valid.
     * If the object expired, returns false
     *
     * @lua@return boolean success
     * @exposed c2.TwitchAccount:is_valid
     */
    bool is_valid() const;

    /**
     * @lua@return string user_login The (login) name of the account
     * @exposed c2.TwitchAccount:login
     */
    QString login() const;

    /**
     * @lua@return string user_id The Twitch user ID of the account
     * @exposed c2.TwitchAccount:id
     */
    QString id() const;

    /**
     * @lua@return string? color Color in chat of this account. `nil` if not yet known
     * @exposed c2.TwitchAccount:color
     */
    std::optional<QString> color() const;

    /**
     * @lua@return boolean is_anon `true` if this account is an anonymous account (no associated Twitch user)
     * @exposed c2.TwitchAccount:is_anon
     */
    bool is_anon() const;

    bool operator==(const TwitchAccountRef &other) const;

    static void createUserType(sol::table &c2);

private:
    std::shared_ptr<TwitchAccount> shared() const;

    std::weak_ptr<TwitchAccount> weak;
};

/* @lua-fragment
---@return string str
function c2.TwitchAccount:__tostring() end
*/

// NOLINTEND(readability-identifier-naming)

}  // namespace chatterino::lua::api
#endif
