// SPDX-FileCopyrightText: 2021 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#include "widgets/settingspages/NicknamesPage.hpp"

#include "Application.hpp"
#include "controllers/accounts/AccountController.hpp"
#include "controllers/nicknames/AccountNicknamesModel.hpp"
#include "controllers/nicknames/Nickname.hpp"
#include "controllers/nicknames/NicknamesModel.hpp"
#include "controllers/userdata/UserDataController.hpp"
#include "providers/twitch/api/Helix.hpp"
#include "providers/twitch/TwitchAccount.hpp"
#include "singletons/Settings.hpp"
#include "util/LayoutCreator.hpp"
#include "widgets/helper/EditableModelView.hpp"

#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPointer>
#include <QPushButton>
#include <QSet>
#include <QStyledItemDelegate>
#include <QTableView>
#include <QTabWidget>

#include <array>
#include <utility>

namespace {

using namespace chatterino;

class UsernameDelegate : public QStyledItemDelegate
{
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    QSet<int> overlaps;

protected:
    void initStyleOption(QStyleOptionViewItem *option,
                         const QModelIndex &index) const override
    {
        QStyledItemDelegate::initStyleOption(option, index);
        if (this->overlaps.contains(index.row()))
        {
            option->palette.setBrush(QPalette::Text,
                                     option->palette.brush(QPalette::Link));
        }
    }
};

class AddAccountNicknameDialog : public QDialog
{
public:
    AddAccountNicknameDialog(QWidget *parent, AccountNicknamesModel *model)
        : QDialog(parent)
        , model_(model)
    {
        this->setWindowTitle("Add nickname");
        auto *form = new QFormLayout(this);
        this->lookupType_->addItems({"Username", "User ID"});
        form->addRow(this->lookupType_, this->user_);
        form->addRow("Nickname:", this->nickname_);
        this->error_->setWordWrap(true);
        this->error_->hide();
        form->addRow(this->error_);
        form->addRow(this->buttons_);
        QObject::connect(this->buttons_, &QDialogButtonBox::accepted, this,
                         &AddAccountNicknameDialog::save);
        QObject::connect(this->buttons_, &QDialogButtonBox::rejected, this,
                         &QDialog::reject);
        this->user_->setFocus();
    }

private:
    void save()
    {
        const auto nickname = this->nickname_->text().trimmed();
        if (nickname.isEmpty())
        {
            this->showError("Enter a nickname.");
            return;
        }
        const bool lookupByUserID = this->lookupType_->currentIndex() == 1;
        auto user = this->user_->text().trimmed();
        if (!lookupByUserID && user.startsWith('@'))
        {
            user.remove(0, 1);
        }
        if (user.isEmpty())
        {
            this->showError(lookupByUserID ? "Enter a User ID."
                                           : "Enter a username.");
            return;
        }
        if (getApp()->getAccounts()->twitch.getCurrent()->isAnon())
        {
            this->showError(
                "You need to be logged in to look up a Twitch account.");
            return;
        }

        this->setLookupPending(true);
        this->error_->setVisible(false);
        const QPointer<AddAccountNicknameDialog> self(this);
        const auto success = [self, nickname](const HelixUser &resolved) {
            if (self == nullptr || !self->isVisible())
            {
                return;
            }
            self->model_->setAccountNickname(resolved.id, resolved.login,
                                             nickname);
            self->accept();
        };
        const auto failure = [self] {
            if (self != nullptr)
            {
                self->setLookupPending(false);
                self->showError("No Twitch account was found.");
            }
        };
        if (lookupByUserID)
        {
            getHelix()->getUserById(user, success, failure);
        }
        else
        {
            getHelix()->getUserByName(user, success, failure);
        }
    }

    void showError(const QString &message)
    {
        this->error_->setText(message);
        this->error_->setVisible(true);
    }

    void setLookupPending(bool pending)
    {
        const bool enabled = !pending;
        this->lookupType_->setEnabled(enabled);
        this->user_->setEnabled(enabled);
        this->nickname_->setEnabled(enabled);
        this->buttons_->button(QDialogButtonBox::Ok)->setEnabled(enabled);
    }

    AccountNicknamesModel *model_;
    QComboBox *lookupType_ = new QComboBox(this);
    QLineEdit *user_ = new QLineEdit(this);
    QLineEdit *nickname_ = new QLineEdit(this);
    QLabel *error_ = new QLabel(this);
    QDialogButtonBox *buttons_ = new QDialogButtonBox(
        QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
};

void checkNicknameDuplicates(QTableView *ruleTable, QTableView *accountTable,
                             UsernameDelegate *ruleNames,
                             UsernameDelegate *accountNames, QLabel *warning)
{
    ruleNames->overlaps.clear();
    accountNames->overlaps.clear();
    const auto &entries = getSettings()->nicknames.raw();
    for (int row = 0; std::cmp_less(row, entries.size()); ++row)
    {
        const auto &rule = entries[static_cast<size_t>(row)];
        if (rule.isRegex() || rule.name().isEmpty())
        {
            continue;
        }
        for (int i = 0; i < row; ++i)
        {
            const auto &other = entries[static_cast<size_t>(i)];
            const auto sensitivity =
                rule.isCaseSensitive() && other.isCaseSensitive()
                    ? Qt::CaseSensitive
                    : Qt::CaseInsensitive;
            if (!other.isRegex() &&
                rule.name().compare(other.name(), sensitivity) == 0)
            {
                ruleNames->overlaps.insert(i);
                ruleNames->overlaps.insert(row);
            }
        }
        for (int i = 0; i < accountTable->model()->rowCount(); ++i)
        {
            const auto name =
                accountTable->model()->index(i, 0).data().toString();
            if (rule.name().compare(name, Qt::CaseInsensitive) == 0)
            {
                ruleNames->overlaps.insert(row);
                accountNames->overlaps.insert(i);
            }
        }
    }
    warning->setVisible(!ruleNames->overlaps.isEmpty());
    ruleTable->viewport()->update();
    accountTable->viewport()->update();
}

}  // namespace

namespace chatterino {

NicknamesPage::NicknamesPage()
{
    this->snapshotNicknames();
    this->managedConnections_.managedConnect(
        getSettings()->nicknames.itemInserted, [this](const auto &) {
            this->legacyNicknamesChanged_ = true;
        });
    this->managedConnections_.managedConnect(
        getSettings()->nicknames.itemRemoved, [this](const auto &) {
            this->legacyNicknamesChanged_ = true;
        });

    LayoutCreator<NicknamesPage> layoutCreator(this);
    auto layout = layoutCreator.setLayoutType<QVBoxLayout>();

    layout.emplace<QLabel>(
        "Nicknames do not work with features such as user highlights and "
        "filters."
        "\nWith those features you will still need to use the user's original "
        "name.");
    auto *warning =
        layout
            .emplace<QLabel>("There are overlapping nickname entries. Only the "
                             "first matching entry will be used.")
            .getElement();
    warning->setWordWrap(true);
    auto tabs = layout.emplace<QTabWidget>();
    this->tabs_ = tabs.getElement();
    this->addAccountsTab();
    this->addRulesTab();

    auto *accountTable = this->accounts_->getTableView();
    auto *ruleTable = this->rules_->getTableView();
    auto *ruleNames = new UsernameDelegate(ruleTable);
    auto *accountNames = new UsernameDelegate(accountTable);
    ruleTable->setItemDelegateForColumn(0, ruleNames);
    accountTable->setItemDelegateForColumn(0, accountNames);
    const auto checkDuplicates = [ruleTable, accountTable, ruleNames,
                                  accountNames, warning] {
        checkNicknameDuplicates(ruleTable, accountTable, ruleNames,
                                accountNames, warning);
    };
    for (auto *source : {accountTable->model(), ruleTable->model()})
    {
        QObject::connect(source, &QAbstractItemModel::rowsInserted, this,
                         checkDuplicates);
        QObject::connect(source, &QAbstractItemModel::rowsRemoved, this,
                         checkDuplicates);
        QObject::connect(source, &QAbstractItemModel::rowsMoved, this,
                         checkDuplicates);
        QObject::connect(source, &QAbstractItemModel::dataChanged, this,
                         checkDuplicates);
    }
    checkDuplicates();
}

void NicknamesPage::addAccountsTab()
{
    auto accounts = LayoutCreator{this->tabs_}.appendTab(new QVBoxLayout,
                                                         "By user ID");
    auto *model = new AccountNicknamesModel(
        getApp()->getUserData(), [this](const QString &id) {
            this->rememberAccountNickname(id);
        });
    this->accounts_ =
        accounts.emplace<EditableModelView>(model, false).getElement();
    auto *table = this->accounts_->getTableView();
    table->setDragDropMode(QAbstractItemView::NoDragDrop);
    table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    std::ignore = this->accounts_->addButtonPressed.connect([this, model] {
        auto *dialog = new AddAccountNicknameDialog(this, model);
        dialog->setWindowModality(Qt::WindowModal);
        dialog->setAttribute(Qt::WA_DeleteOnClose);
        dialog->open();
    });
}

void NicknamesPage::addRulesTab()
{
    auto rules = LayoutCreator{this->tabs_}.appendTab(new QVBoxLayout,
                                                      "By username");
    rules.emplace<QLabel>("Username and regex matches take precedence over "
                          "Twitch account nicknames.");
    this->rules_ = rules
                       .emplace<EditableModelView>(
                           (new NicknamesModel(nullptr))
                               ->initialized(&getSettings()->nicknames))
                       .getElement();
    this->rules_->setTitles(
        {"Username", "Nickname", "Enable regex", "Case-sensitive"});
    this->rules_->addRegexHelpLink();
    auto *header = this->rules_->getTableView()->horizontalHeader();
    header->setSectionResizeMode(QHeaderView::ResizeToContents);
    header->setSectionResizeMode(0, QHeaderView::Stretch);
    header->setSectionResizeMode(1, QHeaderView::Stretch);
    std::ignore = this->rules_->addButtonPressed.connect([] {
        getSettings()->nicknames.append(
            Nickname{"Username", "Nickname", false, false});
    });
}

bool NicknamesPage::filterElements(const QString &query)
{
    const std::array accountFields{0, 1, 2};
    const std::array ruleFields{0, 1};
    const bool accounts =
        this->accounts_->filterSearchResults(query, accountFields);
    const bool rules = this->rules_->filterSearchResults(query, ruleFields);
    if (accounts != rules)
    {
        this->tabs_->setCurrentIndex(accounts ? 0 : 1);
    }
    return accounts || rules;
}

void NicknamesPage::onShow()
{
    this->snapshotNicknames();
}

void NicknamesPage::onSettingsDialogAccepted()
{
    this->snapshotNicknames();
}

void NicknamesPage::onSettingsDialogRejected()
{
    auto *userData = getApp()->getUserData();
    for (const auto &[id, original] :
         std::as_const(this->originalAccountNicknames_).asKeyValueRange())
    {
        // Keep any username changes received while settings were open
        const auto current = userData->getUser(id);
        const auto username = current && !current->lastSeenUsername.isEmpty()
                                  ? current->lastSeenUsername
                                  : original.username;
        userData->setUserNickname(id, username, original.nickname);
    }
    this->originalAccountNicknames_.clear();
    this->restoreLegacyNicknames();
}

void NicknamesPage::rememberAccountNickname(const QString &userID)
{
    if (!this->originalAccountNicknames_.contains(userID))
    {
        const auto user =
            getApp()->getUserData()->getUser(userID).value_or(UserData{});
        this->originalAccountNicknames_.insert(
            userID, AccountNickname{
                        .username = user.lastSeenUsername,
                        .nickname = user.nickname,
                    });
    }
}

void NicknamesPage::snapshotNicknames()
{
    this->originalAccountNicknames_.clear();
    this->originalLegacyNicknames_ = getSettings()->nicknames.raw();
    this->legacyNicknamesChanged_ = false;
}

void NicknamesPage::restoreLegacyNicknames()
{
    if (!this->legacyNicknamesChanged_)
    {
        return;
    }

    auto &nicknames = getSettings()->nicknames;
    while (!nicknames.raw().empty())
    {
        nicknames.removeAt(static_cast<int>(nicknames.raw().size()) - 1);
    }
    for (const auto &nickname : this->originalLegacyNicknames_)
    {
        nicknames.append(nickname);
    }
    this->legacyNicknamesChanged_ = false;
}

}  // namespace chatterino
