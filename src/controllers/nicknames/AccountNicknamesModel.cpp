// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#include "controllers/nicknames/AccountNicknamesModel.hpp"

#include "controllers/userdata/UserDataController.hpp"

#include <algorithm>
#include <utility>

namespace chatterino {

AccountNicknamesModel::AccountNicknamesModel(
    IUserDataController *userData,
    std::function<void(const QString &)> beforeChange)
    : userData_(userData)
    , beforeChange_(std::move(beforeChange))
{
    this->connections_.managedConnect(userData->userDataUpdated(), [this] {
        this->refresh();
    });
    this->refresh();
}

int AccountNicknamesModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : static_cast<int>(this->accounts_.size());
}

int AccountNicknamesModel::columnCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : 3;
}

QVariant AccountNicknamesModel::headerData(int section,
                                           Qt::Orientation orientation,
                                           int role) const
{
    if (orientation != Qt::Horizontal || role != Qt::DisplayRole)
    {
        return {};
    }
    switch (section)
    {
        case 0:
            return "Username";
        case 1:
            return "User ID";
        case 2:
            return "Nickname";
        default:
            return {};
    }
}

QVariant AccountNicknamesModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || (role != Qt::DisplayRole && role != Qt::EditRole))
    {
        return {};
    }
    const auto &account = this->accounts_[static_cast<size_t>(index.row())];
    switch (index.column())
    {
        case 0:
            return account.username;
        case 1:
            return account.id;
        case 2:
            return account.nickname;
        default:
            return {};
    }
}

Qt::ItemFlags AccountNicknamesModel::flags(const QModelIndex &index) const
{
    auto result = QAbstractTableModel::flags(index);
    if (index.column() == 2)
    {
        result |= Qt::ItemIsEditable;
    }
    return result;
}

bool AccountNicknamesModel::setData(const QModelIndex &index,
                                    const QVariant &value, int role)
{
    if (role != Qt::EditRole || index.column() != 2)
    {
        return false;
    }
    const auto id = this->accounts_[static_cast<size_t>(index.row())].id;
    this->setAccountNickname(id, {}, value.toString());
    return true;
}

bool AccountNicknamesModel::removeRows(int row, int count,
                                       const QModelIndex &parent)
{
    if (count != 1 || row < 0 || row >= this->rowCount(parent))
    {
        return false;
    }
    const auto id = this->accounts_[static_cast<size_t>(row)].id;
    this->setAccountNickname(id, {}, {});
    return true;
}

void AccountNicknamesModel::setAccountNickname(const QString &userID,
                                               const QString &username,
                                               const QString &nickname)
{
    if (this->beforeChange_)
    {
        this->beforeChange_(userID);
    }
    this->userData_->setUserNickname(userID, username, nickname);
}

void AccountNicknamesModel::refresh()
{
    auto users = this->userData_->getUsers();
    // Updating the username shouldn't interrupt an edit in the nickname column
    for (int row = this->rowCount() - 1; row >= 0; --row)
    {
        auto &account = this->accounts_[static_cast<size_t>(row)];
        const auto it = users.find(account.id);
        if (it == users.end() || it->second.nickname.isEmpty())
        {
            this->beginRemoveRows({}, row, row);
            this->accounts_.erase(this->accounts_.begin() + row);
            this->endRemoveRows();
            continue;
        }

        const auto update = [this, row](int column, QString &field,
                                        const QString &value) {
            if (field != value)
            {
                field = value;
                const auto index = this->index(row, column);
                Q_EMIT this->dataChanged(index, index);
            }
        };
        update(0, account.username, it->second.lastSeenUsername);
        update(2, account.nickname, it->second.nickname);
        users.erase(it);
    }

    std::vector<Account> added;
    for (const auto &[id, user] : users)
    {
        if (!user.nickname.isEmpty())
        {
            added.push_back({id, user.lastSeenUsername, user.nickname});
        }
    }
    if (added.empty())
    {
        return;
    }
    std::ranges::sort(added, {}, &Account::username);
    this->beginInsertRows(
        {}, this->rowCount(),
        this->rowCount() + static_cast<int>(added.size()) - 1);
    this->accounts_.insert(this->accounts_.end(), added.begin(), added.end());
    this->endInsertRows();
}

}  // namespace chatterino
