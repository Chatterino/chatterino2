// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#pragma once

#include <QDialog>
#include <QList>
#include <QUuid>

namespace chatterino {

class SelectMessageButtonsDialog : public QDialog
{
public:
    SelectMessageButtonsDialog(const QList<QUuid> &previousSelection,
                               QWidget *parent = nullptr);

    const QList<QUuid> &selection() const;

private:
    QList<QUuid> currentSelection_;
};

}  // namespace chatterino
