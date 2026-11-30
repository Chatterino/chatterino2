// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#pragma once

#include <QtCore/QtGlobal>

#ifdef BUILD_CHATTERINO_EMBED_LIB
#    define CHATTERINO_EMBED_EXPORT Q_DECL_EXPORT
#else
#    define CHATTERINO_EMBED_EXPORT Q_DECL_IMPORT
#endif
