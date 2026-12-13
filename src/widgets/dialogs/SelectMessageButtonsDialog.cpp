// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#include "widgets/dialogs/SelectMessageButtonsDialog.hpp"

#include "controllers/messagebuttons/MessageButton.hpp"
#include "singletons/Settings.hpp"

#include <QCheckBox>
#include <QLabel>
#include <QPushButton>
#include <QScrollArea>
#include <QVBoxLayout>

namespace chatterino {

SelectMessageButtonsDialog::SelectMessageButtonsDialog(
    const QList<QUuid> &previousSelection, QWidget *parent)
    : QDialog(parent)
{
    auto *vbox = new QVBoxLayout(this);
    auto *itemVbox = new QVBoxLayout;
    auto *buttonBox = new QHBoxLayout;
    auto *okButton = new QPushButton("Ok");
    auto *cancelButton = new QPushButton("Cancel");

    auto *scrollAreaContent = new QWidget;
    scrollAreaContent->setLayout(itemVbox);

    auto *scrollArea = new QScrollArea;
    scrollArea->setWidgetResizable(true);
    scrollArea->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scrollArea->setWidget(scrollAreaContent);

    vbox->addWidget(scrollArea);
    vbox->addLayout(buttonBox);

    buttonBox->addStretch(1);
    buttonBox->addWidget(okButton);
    buttonBox->addWidget(cancelButton);

    QObject::connect(okButton, &QAbstractButton::clicked, this, [this] {
        this->accept();
        this->close();
    });
    QObject::connect(cancelButton, &QAbstractButton::clicked, this, [this] {
        this->reject();
        this->close();
    });

    this->setWindowFlags(
        (this->windowFlags() & ~(Qt::WindowContextHelpButtonHint)) |
        Qt::Dialog | Qt::MSWindowsFixedSizeDialogHint);

    auto availableButtons = getSettings()->messageButtons.readOnly();

    if (availableButtons->empty())
    {
        auto *text = new QLabel("No message buttons defined.\nCreate them in "
                                "Settings -> Message Buttons.");
        itemVbox->addWidget(text);
        return;
    }

    for (const auto &button : *availableButtons)
    {
        auto *checkbox = new QCheckBox(
            QString("%1  (%2)").arg(button.name(), button.action()), this);
        bool alreadySelected = previousSelection.contains(button.id());
        checkbox->setCheckState(alreadySelected ? Qt::CheckState::Checked
                                                : Qt::CheckState::Unchecked);
        if (alreadySelected)
        {
            this->currentSelection_.append(button.id());
        }

        QObject::connect(checkbox, &QCheckBox::checkStateChanged, this,
                         [this, id = button.id()](Qt::CheckState state) {
                             if (state == Qt::Unchecked)
                             {
                                 this->currentSelection_.removeOne(id);
                             }
                             else if (!this->currentSelection_.contains(id))
                             {
                                 this->currentSelection_.append(id);
                             }
                         });

        itemVbox->addWidget(checkbox);
    }
}

const QList<QUuid> &SelectMessageButtonsDialog::selection() const
{
    return this->currentSelection_;
}

}  // namespace chatterino
