// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#include "widgets/helper/SizedNotebook.hpp"

namespace chatterino {

SizedNotebook::SizedNotebook(QWidget *parent)
    : Notebook(parent)
{
    // Only show the header if there is at least one tab.
    this->setShowHeader(false);
    this->setAllowUserTabManagement(false);
}

void SizedNotebook::setShowHeader(bool show)
{
    this->setShowTabs(show);
    this->setShowAddButton(false);
    this->setShowLine(show);
}

QSize SizedNotebook::sizeHint() const
{
    if (auto *sp = this->getSelectedPage())
    {
        QSize hint = sp->sizeHint();
        hint.rheight() += this->height() - sp->height();
        return hint;
    }
    return {0, 0};
}

QSize SizedNotebook::minimumSizeHint() const
{
    QSize hint;
    for (int i = 0, count = this->getPageCount(); i < count; ++i)
    {
        auto *page = this->getPageAt(i);
        if (page)
        {
            hint = hint.expandedTo(page->minimumSizeHint());
        }
    }

    // Add the header to the minimum size.
    if (auto *selected = this->getSelectedPage())
    {
        hint.rheight() += this->height() - selected->height();
    }
    return hint;
}

bool SizedNotebook::hasHeightForWidth() const
{
    if (auto *sp = this->getSelectedPage())
    {
        return sp->hasHeightForWidth();
    }
    return false;
}

int SizedNotebook::heightForWidth(int width) const
{
    if (auto *sp = this->getSelectedPage())
    {
        int hfw = sp->heightForWidth(width);
        return hfw + (this->height() - sp->height());
    }
    return 0;
}

void SizedNotebook::select(QWidget *page, bool focusPage, bool recordInHistory)
{
    Notebook::select(page, focusPage, recordInHistory);
    this->updateGeometry();
}

void SizedNotebook::afterPageAdded()
{
    if (this->getPageCount() > 1 && !this->getShowTabs())
    {
        this->setShowHeader(true);
    }
}

}  // namespace chatterino
