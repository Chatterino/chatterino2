// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#pragma once

#include <QStringView>
#include <QUrl>

namespace chatterino {

/// Combine `path` into `url`.
///
/// - Absolute paths start with `/` and they replace the path.
///   For example "https://example.com/foo" + "/bar/baz" results in
///   "https://example.com/bar/baz".
/// - Anything else is assumed to be relative and gets appended with a slash
///   to the `url`'s path.
///   For example, "https://example.com/foo" + "bar/baz" results in
///   "https://example.com/foo/bar/baz".
QUrl combineUrlWithPath(const QUrl &url, const QString &path);

}  // namespace chatterino
