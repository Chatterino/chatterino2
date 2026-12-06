// SPDX-FileCopyrightText: 2017 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#pragma once

#include <QDateTime>
#include <QString>

#include <chrono>

namespace chatterino {

// format: 1h 23m 42s
// 'components' controls how many most significant components the formatted time will have
QString formatTime(int totalSeconds, int components = 4);
QString formatTime(const QString &totalSecondsString, int components = 4);
QString formatTime(std::chrono::seconds totalSeconds, int components = 4);

/// Format a duration with one component while showing the exact value.
///
/// **Examples**:
/// - `2` formats as `2s`
/// - `120` formats as `2m`
/// - `121` formats as `121s`
///
/// Supports seconds, minutes, hours, and days.
QString formatDurationExact(std::chrono::seconds seconds);

/// Formats a duration that's expected to be long (sevreal months or years) like
/// "4 years, 5 days and 8 hours".
///
/// This includes the components year, month, day, and hour.
QString formatLongFriendlyDuration(const QDateTime &from, const QDateTime &to);

/// Format the remaining time of a countdown, rounded up to the next second.
///
/// **Examples**:
/// - `5s` formats as `00:05`
/// - `4.2s` formats as `00:05`
/// - `10min 3s` formats as `10:03`
/// - `1h 2min 3s` formats as `1:02:03`
///
/// Hours are only included if the remaining time is at least one hour.
QString formatCountdown(std::chrono::milliseconds remaining);

}  // namespace chatterino
