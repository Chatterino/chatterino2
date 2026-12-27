// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#include "controllers/nicknames/AccountNicknamesModel.hpp"

#include "controllers/userdata/UserDataController.hpp"
#include "providers/twitch/api/Helix.hpp"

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
    if (!index.isValid())
    {
        return {};
    }
    const auto &account = this->accounts_[static_cast<size_t>(index.row())];
    if (role == USERNAME_PLACEHOLDER_ROLE && index.column() == 0 &&
        account.username.isEmpty())
    {
        return account.loading ? "(loading...)" : "(not available)";
    }
    if (role != Qt::DisplayRole && role != Qt::EditRole)
    {
        return {};
    }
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
    this->userData_->setUserNickname(userID, nickname);
    if (!username.isEmpty())
    {
        this->setUsername(userID, username);
    }
}

void AccountNicknamesModel::fetchUsernames(IHelix *helix)
{
    CancellationToken token(false);
    this->lookup_ = token;
    QStringList ids;
    ids.reserve(this->rowCount());
    for (auto &account : this->accounts_)
    {
        account.username.clear();
        account.loading = helix != nullptr;
        ids.append(account.id);
    }
    if (ids.isEmpty())
    {
        return;
    }
    Q_EMIT this->dataChanged(this->index(0, 0),
                             this->index(this->rowCount() - 1, 0));
    if (helix == nullptr)
    {
        return;
    }

    constexpr qsizetype batchSize = 100;
    for (qsizetype i = 0; i < ids.size(); i += batchSize)
    {
        const auto batch = ids.mid(i, batchSize);
        const auto finish = [this, token,
                             batch](const std::vector<HelixUser> &users) {
            if (token.isCancelled())
            {
                return;
            }
            for (const auto &id : batch)
            {
                const auto user = std::ranges::find(users, id, &HelixUser::id);
                this->setUsername(
                    id, user == users.end() ? QString{} : user->login);
            }
        };
        helix->fetchUsers(batch, {}, finish, [finish] {
            finish({});
        });
    }
}

void AccountNicknamesModel::setUsername(const QString &userID,
                                        const QString &username)
{
    const auto it = std::ranges::find(this->accounts_, userID, &Account::id);
    if (it == this->accounts_.end() ||
        (!it->loading && it->username == username))
    {
        return;
    }

    it->loading = false;
    it->username = username;
    const auto index =
        this->index(static_cast<int>(it - this->accounts_.begin()), 0);
    Q_EMIT this->dataChanged(index, index);
}

void AccountNicknamesModel::refresh()
{
    auto users = this->userData_->getUsers();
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

        if (account.nickname != it->second.nickname)
        {
            account.nickname = it->second.nickname;
            const auto index = this->index(row, 2);
            Q_EMIT this->dataChanged(index, index);
        }
        users.erase(it);
    }

    std::vector<Account> added;
    for (const auto &[id, user] : users)
    {
        if (!user.nickname.isEmpty())
        {
            added.push_back({id, {}, user.nickname});
        }
    }
    if (added.empty())
    {
        return;
    }
    std::ranges::sort(added, {}, &Account::id);
    this->beginInsertRows(
        {}, this->rowCount(),
        this->rowCount() + static_cast<int>(added.size()) - 1);
    this->accounts_.insert(this->accounts_.end(), added.begin(), added.end());
    this->endInsertRows();
}

}  // namespace chatterino
