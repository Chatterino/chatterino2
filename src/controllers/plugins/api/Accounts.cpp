// SPDX-FileCopyrightText: 2025 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#ifdef CHATTERINO_HAVE_PLUGINS

#    include "controllers/plugins/api/Accounts.hpp"

#    include "Application.hpp"
#    include "controllers/accounts/AccountController.hpp"
#    include "controllers/plugins/api/TwitchAccountRef.hpp"

#    include <sol/sol.hpp>

namespace chatterino::lua::api {

void createAccounts(sol::table &c2)
{
    c2.set_function("current_account", [] {
        return TwitchAccountRef(getApp()->getAccounts()->twitch.getCurrent());
    });
}

}  // namespace chatterino::lua::api

#endif
