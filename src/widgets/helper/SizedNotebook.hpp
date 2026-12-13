// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#pragma once

#include "widgets/Notebook.hpp"

namespace chatterino {

/// A `Notebook` that adopts the size of its contents.
class SizedNotebook : public Notebook
{
public:
    SizedNotebook(QWidget *parent = nullptr);

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;
    bool hasHeightForWidth() const override;
    int heightForWidth(int width) const override;

    void select(QWidget *page, bool focusPage = true,
                bool recordInHistory = true) override;

protected:
    void afterPageAdded() override;

private:
    void setShowHeader(bool show);
};

}  // namespace chatterino
