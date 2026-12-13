// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#pragma once

#include "common/SignalVectorModel.hpp"
#include "controllers/messagebuttons/MessageButton.hpp"

#include <QObject>

namespace chatterino {

class MessageButtonModel : public SignalVectorModel<MessageButton>
{
public:
    explicit MessageButtonModel(QObject *parent);

    enum Column {
        Name = 0,
        Action = 1,
        Icon = 2,
        COUNT,
    };

protected:
    // turn a vector item into a model row
    MessageButton getItemFromRow(std::vector<QStandardItem *> &row,
                                 const MessageButton &original,
                                 std::optional<QModelIndex> index,
                                 std::optional<int> role) override;

    // turns a row in the model into a vector item
    void getRowFromItem(const MessageButton &item,
                        std::vector<QStandardItem *> &row) override;
};

}  // namespace chatterino
