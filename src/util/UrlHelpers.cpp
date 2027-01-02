// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#include "util/UrlHelpers.hpp"

namespace chatterino {

QUrl combineUrlWithPath(const QUrl &url, const QString &path)
{
    QUrl child(url);
    if (path.startsWith('/'))
    {
        child.setPath(path, QUrl::StrictMode);
    }
    else
    {
        QString currentPath = child.path(QUrl::FullyEncoded);
        if (!currentPath.endsWith('/'))
        {
            currentPath += '/';
        }
        currentPath += path;
        child.setPath(currentPath, QUrl::StrictMode);
    }
    return child;
}

}  // namespace chatterino
