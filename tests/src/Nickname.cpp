// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#include "controllers/nicknames/Nickname.hpp"

#include "controllers/accounts/AccountController.hpp"
#include "controllers/nicknames/AccountNicknamesModel.hpp"
#include "mocks/BaseApplication.hpp"
#include "mocks/Helix.hpp"
#include "mocks/UserData.hpp"
#include "Test.hpp"
#include "widgets/settingspages/NicknamesPage.hpp"

#include <QApplication>
#include <QLineEdit>
#include <QPointer>
#include <QTableView>
#include <QTabWidget>

using namespace chatterino;

namespace {

class NicknameApplication : public mock::BaseApplication
{
public:
    IUserDataController *getUserData() override
    {
        return &this->userData;
    }

    AccountController *getAccounts() override
    {
        return &this->accounts;
    }

    AccountController accounts;
    mock::UserDataController userData;
};

}  // namespace

TEST(Nickname, UserNicknameSerialization)
{
    UserData user{
        .nickname = "Pie Ladder",
    };

    rapidjson::Document document;
    const auto json =
        pajlada::Serialize<UserData>::get(user, document.GetAllocator());

    bool error = false;
    const auto restored = pajlada::Deserialize<UserData>::get(json, &error);
    EXPECT_FALSE(error);
    EXPECT_EQ(restored.nickname, "Pie Ladder");
    EXPECT_FALSE(json.HasMember("username"));
}

TEST(Nickname, RegexCanRemoveText)
{
    Nickname nickname{"lol$", {}, true, false};

    EXPECT_EQ(nickname.match("forsenlol"), "forsen");
}

TEST(Nickname, LegacyRulesOverrideAccountNickname)
{
    mock::BaseApplication app;
    mock::UserDataController userData;
    app.settings.nicknames.append(Nickname{"^pajlada.*$", "paja", true, false});
    userData.setUserNickname("11148817", "Pie Ladder");
    EXPECT_EQ(userData.getUser("11148817").value_or(UserData{}).nickname,
              "Pie Ladder");

    // A matching regex entry takes precedence over the account nickname.
    EXPECT_EQ(app.settings.matchNickname("pajlada2", "11148817", &userData),
              "paja");

    // Without the regex entry, the account nickname is used.
    app.settings.nicknames.removeAt(
        static_cast<int>(app.settings.nicknames.raw().size()) - 1);
    EXPECT_EQ(app.settings.matchNickname("pajlada2", "11148817", &userData),
              "Pie Ladder");

    app.settings.nicknames.append(Nickname{"^pajlada.*$", "paja", true, false});

    // The regex entry also matches users without an account nickname.
    EXPECT_EQ(app.settings.matchNickname("pajlada", "117691339", &userData),
              "paja");

    // Removing the account nickname does not affect the regex entry.
    userData.setUserNickname("11148817", "");
    EXPECT_FALSE(userData.getUser("11148817"));
    EXPECT_EQ(app.settings.matchNickname("pajlada2", "11148817", &userData),
              "paja");
}

TEST(Nickname, UsernameUpdatePreservesActiveEditor)
{
    mock::BaseApplication app;
    mock::UserDataController userData;
    userData.setUserNickname("11148817", "Pie Ladder");
    AccountNicknamesModel model{&userData};
    QTableView view;
    view.setModel(&model);
    view.show();

    mock::Helix helix;
    ResultCallback<std::vector<HelixUser>> onSuccess;
    EXPECT_CALL(helix, fetchUsers(QStringList{"11148817"}, QStringList{},
                                  testing::_, testing::_))
        .WillOnce(testing::SaveArg<2>(&onSuccess));
    model.fetchUsernames(&helix);
    ASSERT_TRUE(onSuccess);

    // Start editing the nickname before the username is fetched
    const auto row = model.rowCount({}) - 1;
    const auto nicknameIndex = model.index(row, 2);
    view.edit(nicknameIndex);
    QApplication::processEvents();
    QPointer<QLineEdit> editor = view.findChild<QLineEdit *>();
    ASSERT_FALSE(editor.isNull());
    editor->setText("unfinished nickname");

    onSuccess(
        {HelixUser(QJsonObject{{"id", "11148817"}, {"login", "pajlada"}})});
    QApplication::processEvents();

    // The unfinished nickname remains in the editor.
    ASSERT_FALSE(editor.isNull());
    EXPECT_EQ(editor->text(), "unfinished nickname");

    // The new username is displayed in the row.
    EXPECT_EQ(model.data(model.index(row, 0), Qt::DisplayRole), "pajlada");
    EXPECT_FALSE(model.index(row, 0)
                     .data(AccountNicknamesModel::USERNAME_PLACEHOLDER_ROLE)
                     .isValid());

    // Reopening settings while logged out clears the previous username
    model.fetchUsernames(nullptr);
    EXPECT_EQ(model.index(row, 0).data(
                  AccountNicknamesModel::USERNAME_PLACEHOLDER_ROLE),
              "(not available)");
    EXPECT_EQ(model.index(row, 1).data(), "11148817");
}

TEST(Nickname, UsernameLookup)
{
    mock::BaseApplication app;
    mock::UserDataController userData;
    userData.setUserNickname("11148817", "Pie Ladder");
    AccountNicknamesModel model{&userData};
    mock::Helix helix;
    ResultCallback<std::vector<HelixUser>> onSuccess;
    HelixFailureCallback onFailure;
    EXPECT_CALL(helix,
                fetchUsers(testing::_, testing::_, testing::_, testing::_))
        .WillOnce(testing::SaveArg<2>(&onSuccess))
        .WillOnce(testing::SaveArg<3>(&onFailure));

    const auto username = model.index(0, 0);
    constexpr auto placeholder =
        AccountNicknamesModel::USERNAME_PLACEHOLDER_ROLE;
    model.fetchUsernames(&helix);
    EXPECT_EQ(username.data(placeholder), "(loading...)");
    EXPECT_TRUE(username.data().toString().isEmpty());

    // Twitch can omit a user even if the request succeeds
    ASSERT_TRUE(onSuccess);
    onSuccess({});
    EXPECT_EQ(username.data(placeholder), "(not available)");

    model.fetchUsernames(&helix);
    ASSERT_TRUE(onFailure);
    onFailure();
    EXPECT_EQ(username.data(placeholder), "(not available)");
    EXPECT_TRUE(username.data().toString().isEmpty());
}

TEST(Nickname, AccountRowsUseUserData)
{
    mock::BaseApplication app;
    mock::UserDataController userData;
    userData.setUserNickname("11148817", "Pie Ladder");
    AccountNicknamesModel model{&userData};
    QTableView view;
    view.setModel(&model);
    view.show();
    QApplication::processEvents();
    const auto row = model.rowCount({}) - 1;

    int dataChanged = 0;
    QObject::connect(&model, &QAbstractItemModel::dataChanged, [&dataChanged] {
        ++dataChanged;
    });

    // Editing an account row updates the stored nickname.
    ASSERT_TRUE(model.setData(model.index(row, 2), "paja", Qt::EditRole));
    const auto updated = userData.getUser("11148817");
    ASSERT_TRUE(updated);
    EXPECT_EQ(updated.value_or(UserData{}).nickname, "paja");

    // Model observers are notified of the edit.
    EXPECT_GT(dataChanged, 0);

    // Removing the account row clears the stored nickname.
    ASSERT_TRUE(model.removeRow(row));
    QApplication::processEvents();
    EXPECT_FALSE(userData.getUser("11148817"));

    // The removed row disappears from the table.
    EXPECT_EQ(model.rowCount(), 0);
}

TEST(Nickname, CancelRestoresAccountNickname)
{
    NicknameApplication app;
    const auto legacyEntries = app.settings.nicknames.raw().size();
    app.userData.setUserNickname("11148817", "Pie Ladder");
    app.userData.setUserNotes("11148817", "old note");
    NicknamesPage page;
    auto *tabs = page.findChild<QTabWidget *>();
    ASSERT_NE(tabs, nullptr);
    ASSERT_EQ(tabs->count(), 2);
    auto *table = tabs->widget(0)->findChild<QTableView *>();
    ASSERT_NE(table, nullptr);
    // NOLINTNEXTLINE(clazy-unneeded-cast)
    auto *model = dynamic_cast<AccountNicknamesModel *>(table->model());
    ASSERT_NE(model, nullptr);
    const auto row = model->rowCount({}) - 1;

    ASSERT_TRUE(model->removeRow(row));
    app.settings.nicknames.append(Nickname{"pajlada", "paja", false, false});
    app.userData.setUserNotes("11148817", "new note");

    // Cancelling restores the account nickname.
    page.onSettingsDialogRejected();
    const auto restored = app.userData.getUser("11148817");
    ASSERT_TRUE(restored);
    const auto restoredData = restored.value_or(UserData{});
    EXPECT_EQ(restoredData.nickname, "Pie Ladder");

    // The account row is restored in the table.
    EXPECT_EQ(model->rowCount({}), row + 1);

    // The added legacy entry is removed.
    EXPECT_EQ(app.settings.nicknames.raw().size(), legacyEntries);

    // Unrelated user data is left unchanged.
    EXPECT_EQ(restoredData.notes, "new note");
}

TEST(Nickname, CancelRestoresLegacyNickname)
{
    NicknameApplication app;
    const auto legacyEntries = app.settings.nicknames.raw().size();
    app.settings.nicknames.append(
        Nickname{"pajlada", "Pie Ladder", false, false});
    NicknamesPage page;
    auto *tabs = page.findChild<QTabWidget *>();
    ASSERT_NE(tabs, nullptr);
    ASSERT_EQ(tabs->count(), 2);
    auto *table = tabs->widget(0)->findChild<QTableView *>();
    ASSERT_NE(table, nullptr);
    // NOLINTNEXTLINE(clazy-unneeded-cast)
    auto *model = dynamic_cast<AccountNicknamesModel *>(table->model());
    ASSERT_NE(model, nullptr);

    model->setAccountNickname("11148817", "pajlada", "paja");
    app.settings.nicknames.removeAt(static_cast<int>(legacyEntries));

    // Cancelling removes the new account nickname.
    page.onSettingsDialogRejected();
    EXPECT_FALSE(app.userData.getUser("11148817"));

    // The removed legacy entry is restored.
    ASSERT_EQ(app.settings.nicknames.raw().size(), legacyEntries + 1);
    EXPECT_EQ(app.settings.nicknames.readOnly()->back().name(), "pajlada");
    EXPECT_EQ(app.settings.nicknames.readOnly()->back().replace(),
              "Pie Ladder");
}

TEST(Nickname, SeparateAccountAndUsernameRules)
{
    NicknameApplication app;
    app.userData.setUserNickname("11148817", "Pie Ladder");
    app.settings.nicknames.append(Nickname{"forsen", "seb", false, false});
    NicknamesPage page;
    auto *tabs = page.findChild<QTabWidget *>();
    ASSERT_NE(tabs, nullptr);
    ASSERT_EQ(tabs->count(), 2);
    auto *table = tabs->widget(1)->findChild<QTableView *>();
    ASSERT_NE(table, nullptr);
    auto *model = table->model();

    // Editing a username entry updates the corresponding setting
    ASSERT_TRUE(
        model->setData(model->index(model->rowCount() - 1, 0), "forsen2"));
    EXPECT_EQ(app.settings.nicknames.readOnly()->back().name(), "forsen2");

    // Searching switches to the tab containing the matching entry
    EXPECT_TRUE(page.filterElements("forsen2"));
    EXPECT_EQ(tabs->currentIndex(), 1);
    EXPECT_TRUE(page.filterElements("11148817"));
    EXPECT_EQ(tabs->currentIndex(), 0);
}
