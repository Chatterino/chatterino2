// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#pragma once

#include "widgets/settingspages/SettingsPage.hpp"

namespace chatterino {

/// Settings page to define message buttons. Which buttons are shown is
/// selected per split ("Set message buttons…" in the split menu).
class MessageButtonsPage : public SettingsPage
{
public:
    MessageButtonsPage();
};

}  // namespace chatterino
