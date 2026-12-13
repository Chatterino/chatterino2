// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#include "controllers/messagebuttons/MessageButtonModel.hpp"

#include "messages/Image.hpp"
#include "util/LoadPixmap.hpp"
#include "util/PostToThread.hpp"
#include "util/StandardItemHelper.hpp"

#include <QPixmap>

namespace chatterino {

MessageButtonModel::MessageButtonModel(QObject *parent)
    : SignalVectorModel<MessageButton>(Column::COUNT, parent)
{
}

MessageButton MessageButtonModel::getItemFromRow(
    std::vector<QStandardItem *> &row, const MessageButton &original,
    std::optional<QModelIndex> index, std::optional<int> role)
{
    return MessageButton(row[Column::Name]->data(Qt::DisplayRole).toString(),
                         row[Column::Action]->data(Qt::DisplayRole).toString(),
                         row[Column::Icon]->data(Qt::UserRole).toString(),
                         original.id());  // persist id
}

void MessageButtonModel::getRowFromItem(const MessageButton &item,
                                        std::vector<QStandardItem *> &row)
{
    setStringItem(row[Column::Name], item.name());
    setStringItem(row[Column::Action], item.action());
    setFilePathItem(row[Column::Icon], item.iconPath());
    if (!item.iconPath().isEmpty())
    {
        auto oImage = item.image();
        if (oImage.has_value())
        {
            auto url = oImage->get()->url();
            loadPixmapFromUrl(url, [row](const QPixmap &pixmap) {
                postToThread([row, pixmap]() {
                    row[Column::Icon]->setData(pixmap, Qt::DecorationRole);
                });
            });
        }
    }
}

}  // namespace chatterino
