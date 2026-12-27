// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#ifdef CHATTERINO_HAVE_PLUGINS
#    include "controllers/plugins/api/TwitchAccountRef.hpp"

#    include "controllers/plugins/SolTypes.hpp"  // IWYU pragma: keep
#    include "util/WeakPtrHelpers.hpp"

#    include <sol/sol.hpp>

#    include <memory>
#    include <optional>

namespace chatterino::lua::api {

TwitchAccountRef::TwitchAccountRef(std::weak_ptr<TwitchAccount> account)
    : weak(std::move(account))
{
}

bool TwitchAccountRef::is_valid() const
{
    return !this->weak.expired();
}

QString TwitchAccountRef::login() const
{
    return this->shared()->getUserName();
}

QString TwitchAccountRef::id() const
{
    return this->shared()->getUserId();
}

std::optional<QString> TwitchAccountRef::color() const
{
    auto c = this->shared()->color();
    if (c.isValid())
    {
        return c.name(QColor::HexArgb);
    }
    return std::nullopt;
}

bool TwitchAccountRef::is_anon() const
{
    return this->shared()->isAnon();
}

bool TwitchAccountRef::operator==(const TwitchAccountRef &other) const
{
    return weakOwnerEquals(this->weak, other.weak);
}

void TwitchAccountRef::createUserType(sol::table &c2)
{
    c2.new_usertype<TwitchAccountRef>(
        // clang-format off
        "TwitchAccount", sol::no_constructor,
        sol::meta_function::to_string, &TwitchAccountRef::login,
        "is_valid", &TwitchAccountRef::is_valid,
        "login", &TwitchAccountRef::login,
        "id", &TwitchAccountRef::id,
        "color", &TwitchAccountRef::color,
        "is_anon", &TwitchAccountRef::is_anon
        // clang-format on
    );
}

std::shared_ptr<TwitchAccount> TwitchAccountRef::shared() const
{
    auto shared = this->weak.lock();
    if (!shared)
    {
        throw std::runtime_error("Expired account");
    }
    return shared;
}

}  // namespace chatterino::lua::api

#endif
