// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#pragma once

#include "util/CancellationToken.hpp"

#include <pajlada/signals/signalholder.hpp>
#include <QAbstractTableModel>

#include <functional>
#include <vector>

namespace chatterino {

class IHelix;
class IUserDataController;

class AccountNicknamesModel : public QAbstractTableModel
{
public:
    static constexpr int USERNAME_PLACEHOLDER_ROLE = Qt::UserRole + 1;

    explicit AccountNicknamesModel(
        IUserDataController *userData,
        std::function<void(const QString &)> beforeChange = {});

    int rowCount(const QModelIndex &parent = {}) const override;
    int columnCount(const QModelIndex &parent = {}) const override;
    QVariant headerData(int section, Qt::Orientation orientation,
                        int role) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    Qt::ItemFlags flags(const QModelIndex &index) const override;
    bool setData(const QModelIndex &index, const QVariant &value,
                 int role) override;
    bool removeRows(int row, int count,
                    const QModelIndex &parent = {}) override;
    void fetchUsernames(IHelix *helix);
    void setAccountNickname(const QString &userID, const QString &username,
                            const QString &nickname);

private:
    void refresh();
    void setUsername(const QString &userID, const QString &username);

    struct Account {
        QString id;
        QString username;
        QString nickname;
        bool loading = false;
    };

    IUserDataController *userData_;
    std::function<void(const QString &)> beforeChange_;
    std::vector<Account> accounts_;
    ScopedCancellationToken lookup_;
    pajlada::Signals::SignalHolder connections_;
};

}  // namespace chatterino
