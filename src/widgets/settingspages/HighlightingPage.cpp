// SPDX-FileCopyrightText: 2018 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#include "widgets/settingspages/HighlightingPage.hpp"

#include "controllers/highlights/HighlightBlacklistModel.hpp"
#include "controllers/highlights/HighlightBlacklistUser.hpp"
#include "controllers/highlights/HighlightController.hpp"
#include "controllers/pings/MutedChannelModel.hpp"
#include "singletons/Settings.hpp"
#include "util/LayoutCreator.hpp"
#include "util/Twitch.hpp"
#include "widgets/helper/EditableModelView.hpp"
#include "widgets/helper/TrimRegExpValidator.hpp"
#include "widgets/settingspages/HighlightingWidget.hpp"

#include <QDialog>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QTableView>
#include <QTabWidget>
#include <QVBoxLayout>

#include <optional>

namespace chatterino {

namespace {
std::optional<QString> askForChannelName(QWidget *parent)
{
    QDialog dialog(parent);
    dialog.setWindowTitle("Mute Channel");

    auto *layout = new QVBoxLayout(&dialog);
    layout->addWidget(new QLabel("Channel name: ", &dialog));

    auto *lineEdit = new QLineEdit(&dialog);
    auto *validator = new TrimRegExpValidator(twitchUserNameRegexp(), lineEdit);
    lineEdit->setValidator(validator);
    layout->addWidget(lineEdit);

    auto *buttonBox = new QDialogButtonBox(
        QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    buttonBox->button(QDialogButtonBox::Ok)->setEnabled(false);
    layout->addWidget(buttonBox);

    QObject::connect(buttonBox, &QDialogButtonBox::accepted, &dialog,
                     &QDialog::accept);
    QObject::connect(buttonBox, &QDialogButtonBox::rejected, &dialog,
                     &QDialog::reject);
    QObject::connect(lineEdit, &QLineEdit::textChanged, &dialog,
                     [buttonBox, lineEdit] {
                         buttonBox->button(QDialogButtonBox::Ok)
                             ->setEnabled(lineEdit->hasAcceptableInput());
                     });

    if (dialog.exec() == QDialog::Accepted)
    {
        return lineEdit->text().trimmed();
    }

    return std::nullopt;
}
}  // namespace

HighlightingPage::HighlightingPage()
{
    LayoutCreator<HighlightingPage> layoutCreator(this);

    auto layout = layoutCreator.emplace<QVBoxLayout>().withoutMargin();
    {
        // TABS
        auto tabs = layout.emplace<QTabWidget>();
        {
            // HIGHLIGHTS
            tabs->addTab(new HighlightingWidget, "Highlights");

            auto disabledUsers =
                tabs.appendTab(new QVBoxLayout, "Blacklisted Users");
            {
                disabledUsers.emplace<QLabel>(
                    "Disable notification sounds and highlights from certain "
                    "users (e.g. bots).");
                EditableModelView *view =
                    disabledUsers
                        .emplace<EditableModelView>(
                            (new HighlightBlacklistModel(nullptr))
                                ->initialized(&getSettings()->blacklistedUsers))
                        .getElement();

                view->addRegexHelpLink();
                view->setTitles({"Username", "Enable\nregex"});
                view->getTableView()->horizontalHeader()->setSectionResizeMode(
                    QHeaderView::Fixed);
                view->getTableView()->horizontalHeader()->setSectionResizeMode(
                    0, QHeaderView::Stretch);

                // fourtf: make class extrend BaseWidget and add this to
                // dpiChanged
                QTimer::singleShot(1, [view] {
                    view->getTableView()->resizeColumnsToContents();
                    view->getTableView()->setColumnWidth(0, 200);
                });

                // We can safely ignore this signal connection since we own the view
                std::ignore = view->addButtonPressed.connect([] {
                    getSettings()->blacklistedUsers.append(
                        HighlightBlacklistUser{"blacklisted user", false});
                });
            }

            auto mutedChannelsTab =
                tabs.appendTab(new QVBoxLayout, "Muted Channels");
            {
                mutedChannelsTab.emplace<QLabel>(
                    "Add or remove channels whose highlights sounds and window "
                    "alerts will be muted.");

                EditableModelView *view =
                    mutedChannelsTab
                        .emplace<EditableModelView>(
                            (new MutedChannelModel(nullptr))
                                ->initialized(&getSettings()->mutedChannels),
                            false)
                        .getElement();

                view->setTitles({"Channels"});
                view->setValidationRegexp(twitchUserNameRegexp());
                view->getTableView()->horizontalHeader()->setSectionResizeMode(
                    QHeaderView::Stretch);
                view->getTableView()->setSelectionMode(
                    QAbstractItemView::ExtendedSelection);
                view->getTableView()->setDragDropMode(
                    QAbstractItemView::NoDragDrop);

                std::ignore = view->addButtonPressed.connect([this] {
                    auto name = askForChannelName(this);
                    if (name)
                    {
                        getSettings()->mute(*name);
                    }
                });
            }
        }

        // MISC
        layout.append(createCheckBox(
            "Play highlight sound even when Chatterino is focused",
            getSettings()->highlightAlwaysPlaySound));
        layout.append(createCheckBox(
            "Flash taskbar only stops highlighting when Chatterino is focused",
            getSettings()->longAlerts));
    }
}

}  // namespace chatterino
