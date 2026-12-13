// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#include "widgets/settingspages/MessageButtonsPage.hpp"

#include "controllers/messagebuttons/MessageButton.hpp"
#include "controllers/messagebuttons/MessageButtonModel.hpp"
#include "singletons/Settings.hpp"
#include "util/LayoutCreator.hpp"
#include "util/LoadPixmap.hpp"
#include "util/PostToThread.hpp"
#include "widgets/helper/EditableModelView.hpp"
#include "widgets/helper/IconDelegate.hpp"

#include <QFileDialog>
#include <QHeaderView>
#include <QLabel>
#include <QPointer>
#include <QTableView>

namespace chatterino {

MessageButtonsPage::MessageButtonsPage()
{
    LayoutCreator<MessageButtonsPage> layoutCreator(this);
    auto layout = layoutCreator.setLayoutType<QVBoxLayout>();

    auto *label = layout
                      .emplace<QLabel>(
                          "Message buttons are shown next to chat messages, "
                          "independent of moderation mode and your "
                          "permissions in the channel.<br>"
                          "Define them here, then choose which buttons are "
                          "shown in a split with <b>Set message buttons…</b> "
                          "in the split menu.<br><br>"
                          "Buttons run commands with the same variables as "
                          "moderation buttons, e.g. <i>!so {user.name}</i> or "
                          "<i>/timeout {user.name} 60</i>.<br>"
                          "Without an icon, the first characters of the name "
                          "are shown.")
                      .getElement();
    label->setWordWrap(true);
    label->setStyleSheet("color: #bbb");

    auto *view = layout
                     .emplace<EditableModelView>(
                         (new MessageButtonModel(nullptr))
                             ->initialized(&getSettings()->messageButtons))
                     .getElement();

    view->setTitles({"Name", "Command", "Icon"});
    view->getTableView()->horizontalHeader()->setSectionResizeMode(
        QHeaderView::Interactive);
    view->getTableView()->horizontalHeader()->setSectionResizeMode(
        MessageButtonModel::Column::Action, QHeaderView::Stretch);
    view->getTableView()->setColumnWidth(MessageButtonModel::Column::Name, 150);
    view->getTableView()->setItemDelegateForColumn(
        MessageButtonModel::Column::Icon, new IconDelegate(view));

    QObject::connect(
        view->getTableView(), &QTableView::clicked,
        [this, view](const QModelIndex &clicked) {
            if (clicked.column() != MessageButtonModel::Column::Icon)
            {
                return;
            }

            auto fileUrl = QFileDialog::getOpenFileUrl(
                this, "Open Image", QUrl(), "Image Files (*.png *.jpg *.jpeg)");
            view->getModel()->setData(clicked, fileUrl, Qt::UserRole);
            view->getModel()->setData(clicked, fileUrl.fileName(),
                                      Qt::DisplayRole);
            // Clear the icon if the user canceled the dialog
            if (fileUrl.isEmpty())
            {
                view->getModel()->setData(clicked, QVariant(),
                                          Qt::DecorationRole);
                return;
            }

            // QPointer will be cleared when view is destroyed
            QPointer<EditableModelView> viewtemp = view;
            loadPixmapFromUrl({fileUrl.toString()}, [clicked, view = viewtemp](
                                                        const QPixmap &pixmap) {
                postToThread([clicked, view, pixmap]() {
                    if (view.isNull())
                    {
                        return;
                    }

                    view->getModel()->setData(clicked, pixmap,
                                              Qt::DecorationRole);
                });
            });
        });

    // We can safely ignore this signal connection since we own the view
    std::ignore = view->addButtonPressed.connect([] {
        getSettings()->messageButtons.append(
            MessageButton("Shoutout", "!so {user.name}"));
    });
}

}  // namespace chatterino
