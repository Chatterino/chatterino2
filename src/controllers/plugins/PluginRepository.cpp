// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#ifdef CHATTERINO_HAVE_PLUGINS

#    include "controllers/plugins/PluginRepository.hpp"

#    include "Application.hpp"
#    include "common/network/NetworkRequest.hpp"
#    include "common/network/NetworkResult.hpp"
#    include "controllers/plugins/PluginController.hpp"
#    include "util/UrlHelpers.hpp"

using namespace Qt::Literals;

namespace chatterino {

const QString DEFAULT_PLUGIN_REPOSITORY = u"http://localhost:8080/"_s;

PluginRepository::PluginRepository(const QString &url)
{
    if (url == u"(default)")
    {
        this->baseURL = DEFAULT_PLUGIN_REPOSITORY;
    }
    else
    {
        this->baseURL = QUrl(url);
    }
}

bool PluginRepository::hasErrorOrWarnings() const
{
    return !this->error.isEmpty() || !this->warnings.isEmpty();
}

QString PluginRepository::getName() const
{
    return this->name;
}

QUrl PluginRepository::getBaseURL() const
{
    return this->baseURL;
}

QString PluginRepository::getError() const
{
    return this->error;
}

QString PluginRepository::getWarnings() const
{
    return this->warnings;
}

std::span<const RemotePluginPtr> PluginRepository::getPlugins() const
{
    return this->plugins;
}

RemotePluginPtr PluginRepository::getPluginByID(QStringView id) const
{
    auto it = std::ranges::find_if(this->plugins, [&](const auto &plugin) {
        return plugin->id == id;
    });
    if (it != this->plugins.end())
    {
        return *it;
    }
    return nullptr;
}

void PluginRepository::load()
{
    if (this->baseURL.scheme() != u"https" && this->baseURL.scheme() != u"http")
    {
        this->error = u"URL scheme must be http(s)"_s;
        this->onLoaded.invoke();
        return;
    }

    NetworkRequest(this->fileUrl(u"meta.json"_s))
        .timeout(10 * 1000)
        .onSuccess([weak = this->weak_from_this()](const NetworkResult &res) {
            auto self = weak.lock();
            if (!self)
            {
                return;
            }

            const auto json = res.parseJson();
            auto loadRes = self->loadFromJson(json);
            if (!loadRes)
            {
                assert(self->error.isEmpty());
                self->error = std::move(loadRes).error();
            }
            self->onLoaded.invoke();
        })
        .onError([weak = this->weak_from_this()](const NetworkResult &res) {
            auto self = weak.lock();
            if (!self)
            {
                return;
            }
            self->error = u"Failed to fetch metadata: " % res.formatError();
            self->onLoaded.invoke();
        })
        .execute();
}

QUrl PluginRepository::fileUrl(const QString &filename) const
{
    return combineUrlWithPath(this->baseURL, filename);
}

ExpectedStr<void> PluginRepository::loadFromJson(const QJsonObject &root)
{
    // This should match with the JSON schema(s).
    static const QRegularExpression nameRegex(uR"(^[\w +\.\-_':&]+$)"_s);
    static const QRegularExpression idRegex(uR"(^[A-Za-z][\w+\.\-_@~]*$)"_s);

    const auto meta = root["metadata"_L1].toObject();
    if (meta.isEmpty())
    {
        return makeUnexpected(u"Invalid or missing 'metadata' object."_s);
    }

    this->name = meta["name"_L1].toString();
    if (this->name.isEmpty())
    {
        return makeUnexpected(u"Empty or missing 'name'"_s);
    }

    if (!nameRegex.match(this->name).hasMatch())
    {
        return makeUnexpected(
            u"Invalid name. Names must only contain alphanumeric characters, spaces, and selected special characters."_s);
    }

    auto pushWarning = [&](const auto &str) {
        if (!this->warnings.isEmpty())
        {
            this->warnings += '\n';
        }
        this->warnings += str;
    };

    auto pluginsVal = root["plugins"_L1];
    if (!pluginsVal.isArray())
    {
        return makeUnexpected(u"Missing or non-array 'plugins'"_s);
    }

    const auto plugins = pluginsVal.toArray();
    for (const auto jsonRef : plugins)
    {
        const auto pluginObj = jsonRef.toObject();
        auto pluginPtr = std::make_shared<RemotePlugin>(pluginObj);
        pluginPtr->repository = this->weak_from_this();
        if (!idRegex.match(pluginPtr->id).hasMatch())
        {
            pushWarning("- ID '" % pluginPtr->id.toHtmlEscaped() %
                        "' is invalid.");
            continue;
        }
        if (!pluginPtr->meta.isValid())
        {
            QString warning = u"- " % pluginPtr->id.toHtmlEscaped() %
                              u" contains invalid metadata: ";
            bool first = true;
            for (const auto &err : pluginPtr->meta.errors)
            {
                if (first)
                {
                    first = false;
                }
                else
                {
                    warning += u", ";
                }
                warning += err;
            }
            pushWarning(warning);
            continue;
        }
        pluginPtr->meta.remoteBaseURL = this->baseURL.toEncoded(
            QUrl::FullyEncoded | QUrl::StripTrailingSlash |
            QUrl::NormalizePathSegments);

        if (pluginPtr->downloadPath.isEmpty())
        {
            pluginPtr->downloadPath = pluginPtr->id;
        }
        pluginPtr->downloadURL = this->fileUrl(pluginPtr->downloadPath);
        if (!pluginPtr->downloadURL.isValid())
        {
            pushWarning("- " % pluginPtr->id.toHtmlEscaped() %
                        " contains an invalid download URL");
            continue;
        }

        this->plugins.emplace_back(std::move(pluginPtr));
    }

    return {};
}

QString PluginRepository::createSummary() const
{
    QString buf = u"Repository "_s;
    buf += this->name;
    buf += '\n';

    QStringView separator = u"---------\n";

    if (this->hasErrorOrWarnings())
    {
        buf += separator;
    }
    if (!this->error.isEmpty())
    {
        buf += u"Error: ";
        buf += this->error;
        buf += '\n';
    }
    if (!this->warnings.isEmpty())
    {
        buf += this->warnings;
        buf += '\n';
    }

    buf += separator;
    for (const auto &plugin : this->plugins)
    {
        buf += u"id=";
        buf += plugin->id;
        buf += u", version=";
        buf += plugin->meta.version.to_string();

        const auto *existing =
            getApp()->getPlugins()->getPluginByID(plugin->id);
        if (existing)
        {
            bool related = existing->meta.isRelatedTo(plugin->meta);
            if (related)
            {
                buf += u", is-installed";
                if (existing->meta.version < plugin->meta.version)
                {
                    buf += u", online-is-newer";
                }
            }
            else
            {
                buf += u", installed-unrelated";
            }
        }

        buf += '\n';
    }
    buf += separator;
    return buf;
}

}  // namespace chatterino

#endif
