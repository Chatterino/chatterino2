// SPDX-FileCopyrightText: 2024 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#ifdef CHATTERINO_HAVE_PLUGINS
#    include "controllers/plugins/SolTypes.hpp"

#    include "Application.hpp"
#    include "common/QLogging.hpp"
#    include "controllers/plugins/api/Message.hpp"
#    include "controllers/plugins/LuaAPI.hpp"
#    include "controllers/plugins/PluginController.hpp"
#    include "messages/Link.hpp"

#    include <QObject>
#    include <QStringBuilder>
#    include <sol/thread.hpp>

namespace {

/// Get a `QSize`/`QSizeF`
template <typename T, typename Value>
T qSizeLikeGet(lua_State *L, int index, sol::stack::record &tracking)
{
    auto tbl = sol::stack::get<sol::table>(L, index, tracking);
    switch (tbl.size())
    {
        case 0: {
            auto [w, h] = tbl.get<std::optional<Value>, std::optional<Value>>(
                "width", "height");
            return {w.value_or(Value{}), h.value_or(Value{})};
        }
        case 2: {
            auto [w, h] = tbl.get<Value, Value>(1, 2);
            return {w, h};
        }
        default:
            throw std::runtime_error("Expected a table with {width, height} "
                                     "either as an array or with named keys");
    }
}

}  // namespace

namespace chatterino::lua {

using namespace Qt::Literals;

Plugin *ThisPluginState::plugin()
{
    if (this->plugptr_ != nullptr)
    {
        return this->plugptr_;
    }
    auto *pl = getApp()->getPlugins()->getPluginByStatePtr(this->state_);
    if (pl == nullptr)
    {
        throw std::runtime_error("internal error: missing plugin");
    }
    this->plugptr_ = pl;
    return pl;
}

QString errorResultToString(const sol::protected_function_result &result)
{
    assert(!result.valid() &&
           "This function must be called on invalid/error results");

    auto optString = sol::stack::check_get<QString>(result.lua_state(), -1);
    if (optString)
    {
        return *std::move(optString);
    }

    // If we get here, the stack didn't contain a string at the top. This is
    // valid in Lua, but unconventional. Error handlers typically expect a
    // string at the top of the stack.
    //
    // There can be many reasons for this; here are three:
    // - A C++ function was not wrapped in a trampoline (i.e. try{} catch{}).
    //   sol usually does this for us, but there are some exceptions.
    //   If that's the case, then Lua will catch our error in a catch(...).
    //   It effectively swallows the error. This won't always cause us to end up
    //   here. For example, a function that takes a string as an argument will
    //   have this string at the top of the stack. When the error is swallowed,
    //   we'd return that argument as the error. Unfortunately, we can't detect
    //   this.
    //   The workaround here is to use luaL_error() instead of C++ exceptions.
    //   That function will eventually throw an error too, so the stack is
    //   properly unwound (requires Lua being compiled as C++).
    //
    // - The error is popped _during unwinding_ (due to RAII).
    //   If an error is thrown and a function in the C++ call stack has
    //   variables with a destructor that pops a value from the Lua stack, this
    //   might occur.
    //   You can detect where the error is removed by setting a breakpoint
    //   in lua_settop() (lapi.c) once the unwinding begins (most debuggers
    //   allow breaking on C++ exceptions).
    //
    // - One can also raise an error from Lua by calling
    //   `error(message[, level])`. The `message` is the "error object". As with
    //   `lua_error()`, the object passed doesn't need to be a string, but it's
    //   one by convention. If we get here because of this, that's not a bug.
    return u"(no error message) "
           "Unless an error without a message string was explicitly thrown, "
           "this is a bug in Chatterino. Please report this."_s;
}

void logError(Plugin *plugin, QStringView context, const QString &msg)
{
    QString fullMessage = context % u" - " % msg;
    qCWarning(chatterinoLua).noquote()
        << "[" + plugin->id + ":" + plugin->meta.name + "]" << fullMessage;
    plugin->onLog.invoke(api::LogLevel::Warning, fullMessage);
}

}  // namespace chatterino::lua

// NOLINTBEGIN(readability-named-parameter)
// QString
bool sol_lua_check(sol::types<QString>, lua_State *L, int index,
                   chatterino::FunctionRef<sol::check_handler_type> handler,
                   sol::stack::record &tracking)
{
    return sol::stack::check<const char *>(L, index, handler, tracking);
}

QString sol_lua_get(sol::types<QString>, lua_State *L, int index,
                    sol::stack::record &tracking)
{
    auto str = sol::stack::get<std::string_view>(L, index, tracking);
    return QString::fromUtf8(str.data(), static_cast<qsizetype>(str.length()));
}

int sol_lua_push(sol::types<QString>, lua_State *L, const QString &value)
{
    return sol::stack::push(L, value.toUtf8().data());
}

// QStringList
bool sol_lua_check(sol::types<QStringList>, lua_State *L, int index,
                   chatterino::FunctionRef<sol::check_handler_type> handler,
                   sol::stack::record &tracking)
{
    return sol::stack::check<sol::table>(L, index, handler, tracking);
}

QStringList sol_lua_get(sol::types<QStringList>, lua_State *L, int index,
                        sol::stack::record &tracking)
{
    sol::table table = sol::stack::get<sol::table>(L, index, tracking);
    QStringList result;
    result.reserve(static_cast<qsizetype>(table.size()));
    for (size_t i = 1; i < table.size() + 1; i++)
    {
        result.append(table.get<QString>(i));
    }
    return result;
}

int sol_lua_push(sol::types<QStringList>, lua_State *L,
                 const QStringList &value)
{
    sol::table table = sol::table::create(L, static_cast<int>(value.size()));
    for (const QString &str : value)
    {
        table.add(str);
    }
    return sol::stack::push(L, table);
}

// QByteArray
bool sol_lua_check(sol::types<QByteArray>, lua_State *L, int index,
                   chatterino::FunctionRef<sol::check_handler_type> handler,
                   sol::stack::record &tracking)
{
    return sol::stack::check<const char *>(L, index, handler, tracking);
}

QByteArray sol_lua_get(sol::types<QByteArray>, lua_State *L, int index,
                       sol::stack::record &tracking)
{
    auto str = sol::stack::get<std::string_view>(L, index, tracking);
    return {str.data(), static_cast<qsizetype>(str.length())};
}

int sol_lua_push(sol::types<QByteArray>, lua_State *L, const QByteArray &value)
{
    return sol::stack::push(L,
                            std::string_view(value.constData(), value.size()));
}

// QSize
bool sol_lua_check(sol::types<QSize>, lua_State *L, int index,
                   chatterino::FunctionRef<sol::check_handler_type> handler,
                   sol::stack::record &tracking)
{
    return sol::stack::check<sol::table>(L, index, handler, tracking);
}

QSize sol_lua_get(sol::types<QSize>, lua_State *L, int index,
                  sol::stack::record &tracking)
{
    return qSizeLikeGet<QSize, int>(L, index, tracking);
}

int sol_lua_push(sol::types<QSize>, lua_State *L, const QSize &value)
{
    auto tbl = sol::state_view(L).create_table(2);
    tbl[1] = value.width();
    tbl[2] = value.height();
    return sol::stack::push(L, tbl);
}

// QSizeF
bool sol_lua_check(sol::types<QSizeF>, lua_State *L, int index,
                   chatterino::FunctionRef<sol::check_handler_type> handler,
                   sol::stack::record &tracking)
{
    return sol::stack::check<sol::table>(L, index, handler, tracking);
}

QSizeF sol_lua_get(sol::types<QSizeF>, lua_State *L, int index,
                   sol::stack::record &tracking)
{
    return qSizeLikeGet<QSizeF, qreal>(L, index, tracking);
}

int sol_lua_push(sol::types<QSizeF>, lua_State *L, const QSizeF &value)
{
    auto tbl = sol::state_view(L).create_table(2);
    tbl[1] = value.width();
    tbl[2] = value.height();
    return sol::stack::push(L, tbl);
}

// QJsonObject
bool sol_lua_check(sol::types<QJsonObject>, lua_State *L, int index,
                   chatterino::FunctionRef<sol::check_handler_type> handler,
                   sol::stack::record &tracking)
{
    return sol::stack::check<sol::table>(L, index, handler, tracking);
}

QJsonObject sol_lua_get(sol::types<QJsonObject>, lua_State *L, int index,
                        sol::stack::record &tracking)
{
    QJsonObject ret;
    auto tbl = sol::stack::get<sol::table>(L, index, tracking);
    for (const auto &[key, val] : tbl)
    {
        auto keyStr = key.as<std::optional<QString>>();
        if (!keyStr)
        {
            continue;  // Ignore the array part.
        }
        auto pp = sol::stack::push_pop(val);
        ret.insert(*keyStr, sol::stack::get<QJsonValue>(L, pp.m_index));
    }
    return ret;
}

int sol_lua_push(sol::types<QJsonObject>, lua_State *L,
                 const QJsonObject &value)
{
    auto tbl =
        sol::state_view(L).create_table(0, static_cast<int>(value.size()));
    for (auto it = value.constBegin(); it != value.constEnd(); ++it)
    {
        auto key = it.key();
        if (key.startsWith(u"__"))
        {
            // Ignore anything that looks like a special key.
            continue;
        }
        tbl.raw_set(key, QJsonValue(it.value()));
    }
    return sol::stack::push(L, tbl);
}

// QJsonArray
bool sol_lua_check(sol::types<QJsonArray>, lua_State *L, int index,
                   chatterino::FunctionRef<sol::check_handler_type> handler,
                   sol::stack::record &tracking)
{
    return sol::stack::check<sol::table>(L, index, handler, tracking);
}

QJsonArray sol_lua_get(sol::types<QJsonArray>, lua_State *L, int index,
                       sol::stack::record &tracking)
{
    QJsonArray ret;
    auto tbl = sol::stack::get<sol::table>(L, index, tracking);
    for (size_t i = 1, size = tbl.size(); i <= size; ++i)
    {
        auto pp = sol::stack::push_pop(tbl.get<sol::object>(i));
        ret.append(sol::stack::get<QJsonValue>(L, pp.m_index));
    }
    return ret;
}

int sol_lua_push(sol::types<QJsonArray>, lua_State *L, const QJsonArray &value)
{
    auto tbl =
        sol::state_view(L).create_table(static_cast<int>(value.size()), 0);
    int i = 1;
    for (const auto item : value)
    {
        tbl.set(i, QJsonValue(item));
        ++i;
    }
    return sol::stack::push(L, tbl);
}

// QJsonValue
bool sol_lua_check(sol::types<QJsonValue>, lua_State *L, int index,
                   chatterino::FunctionRef<sol::check_handler_type> handler,
                   sol::stack::record &tracking)
{
    auto indextype = sol::stack_reference(L, index).get_type();
    switch (indextype)
    {
        case sol::type::lua_nil:
        case sol::type::string:
        case sol::type::number:
        case sol::type::boolean:
        case sol::type::table:
            tracking.use(1);
            return true;

        case sol::type::lightuserdata:
            if (lua_touserdata(L, index) == nullptr)
            {
                tracking.use(1);
                return true;
            }
            [[fallthrough]];
        case sol::type::none:
        case sol::type::thread:
        case sol::type::function:
        case sol::type::userdata:
        case sol::type::poly:
            handler(L, index, sol::type::poly, indextype,
                    "only primitives and tables are supported");
            return false;
    }
    handler(L, index, sol::type::poly, indextype, "unknown type");
    return false;
}

QJsonValue sol_lua_get(sol::types<QJsonValue>, lua_State *L, int index,
                       sol::stack::record &tracking)
{
    switch (sol::stack_reference(L, index).get_type())
    {
        case sol::type::lua_nil:
            tracking.use(1);
            return {QJsonValue::Null};
        case sol::type::string:
            return sol::stack::get<QString>(L, index, tracking);
        case sol::type::number: {
            if (lua_isinteger(L, index) != 0)
            {
                return sol::stack::get<long long>(L, index, tracking);
            }
            return sol::stack::get<double>(L, index, tracking);
        }

        case sol::type::lightuserdata: {
            auto *ptr = lua_touserdata(L, index);
            if (!ptr)
            {
                tracking.use(1);
                return {QJsonValue::Null};  // JSON.null
            }
            tracking.use(1);
            return {QJsonValue::Undefined};
        }
        case sol::type::boolean:
            return sol::stack::get<bool>(L, index, tracking);
        case sol::type::table:
            // FIXME: Check if this is an array or object. For now we don't use nested objects.
            return sol::stack::get<QJsonObject>(L, index, tracking);

        case sol::type::none:
        case sol::type::thread:
        case sol::type::function:
        case sol::type::userdata:
        case sol::type::poly:
            tracking.use(1);
            return {QJsonValue::Undefined};
    }
    tracking.use(1);
    return {QJsonValue::Undefined};
}

int sol_lua_push(sol::types<QJsonValue>, lua_State *L, const QJsonValue &value)
{
    switch (value.type())
    {
        case QJsonValue::Null:
            return sol::stack::push(L, sol::nil);
        case QJsonValue::Bool:
            return sol::stack::push(L, value.toBool());
        case QJsonValue::Double:
            return sol::stack::push(L, value.toDouble());
        case QJsonValue::String:
            return sol::stack::push(L, value.toString());
        case QJsonValue::Array:
            return sol::stack::push(L, value.toArray());
        case QJsonValue::Object:
            return sol::stack::push(L, value.toObject());
        case QJsonValue::Undefined:
            return sol::stack::push(L, sol::nil);
    }
    return sol::stack::push(L, sol::nil);
}

namespace chatterino::lua {

// ThisPluginState

bool sol_lua_check(
    sol::types<chatterino::lua::ThisPluginState>, lua_State * /*L*/,
    int /* index*/,
    chatterino::FunctionRef<sol::check_handler_type> /* handler*/,
    sol::stack::record & /*tracking*/)
{
    return true;
}

chatterino::lua::ThisPluginState sol_lua_get(
    sol::types<chatterino::lua::ThisPluginState>, lua_State *L, int /*index*/,
    sol::stack::record &tracking)
{
    tracking.use(0);
    return {L};
}

int sol_lua_push(sol::types<chatterino::lua::ThisPluginState>, lua_State *L,
                 const chatterino::lua::ThisPluginState &value)
{
    return sol::stack::push(L, sol::thread(L, value));
}

}  // namespace chatterino::lua

namespace chatterino {

// Link
bool sol_lua_check(sol::types<chatterino::Link>, lua_State *L, int index,
                   chatterino::FunctionRef<sol::check_handler_type> handler,
                   sol::stack::record &tracking)
{
    return sol::stack::check<sol::table>(L, index, handler, tracking);
}

chatterino::Link sol_lua_get(sol::types<chatterino::Link>, lua_State *L,
                             int index, sol::stack::record &tracking)
{
    sol::table table = sol::stack::get<sol::table>(L, index, tracking);

    auto ty =
        table.get<sol::optional<lua::api::message::ExposedLinkType>>("type");
    if (!ty)
    {
        throw std::runtime_error("Missing 'type' in Link");
    }
    auto value = table.get<sol::optional<QString>>("value");
    if (!value)
    {
        throw std::runtime_error("Missing 'value' in Link");
    }

    return {static_cast<Link::Type>(*ty), *value};
}

int sol_lua_push(sol::types<chatterino::Link>, lua_State *L,
                 const chatterino::Link &value)
{
    sol::table table = sol::table::create(L, 0, 2);
    table.set("type",
              static_cast<lua::api::message::ExposedLinkType>(value.type));
    table.set("value", value.value);
    return sol::stack::push(L, table);
}

}  // namespace chatterino

// NOLINTEND(readability-named-parameter)

#endif
