// SPDX-FileCopyrightText: 2018 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#pragma once

#include "controllers/nicknames/Nickname.hpp"
#include "widgets/settingspages/SettingsPage.hpp"

#include <QMap>

#include <vector>

class QTabWidget;

namespace chatterino {

class EditableModelView;

class NicknamesPage : public SettingsPage
{
public:
    NicknamesPage();
    bool filterElements(const QString &query) override;
    void onShow() override;
    void onSettingsDialogAccepted() override;
    void onSettingsDialogRejected() override;

private:
    struct AccountNickname {
        QString username;
        QString nickname;
    };

    void addAccountsTab();
    void addRulesTab();
    void rememberAccountNickname(const QString &userID);
    void snapshotNicknames();
    void restoreLegacyNicknames();

    QTabWidget *tabs_;
    EditableModelView *accounts_;
    EditableModelView *rules_;
    QMap<QString, AccountNickname> originalAccountNicknames_;
    std::vector<Nickname> originalLegacyNicknames_;
    bool legacyNicknamesChanged_{};
};

}  // namespace chatterino
