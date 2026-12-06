// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#include "widgets/splits/SplitBanner.hpp"

#include "singletons/Theme.hpp"

#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPaintEvent>
#include <QVBoxLayout>

namespace chatterino {

SplitBanner::SplitBanner(QWidget *parent)
    : BaseWidget(parent)
    , contentBox_(new QVBoxLayout())
    , headerRow_(new QHBoxLayout())
    , headerLabel_(new QLabel(this))
    , countdownLabel_(new QLabel(this))
{
    this->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Minimum);

    auto *outerBox = new QVBoxLayout(this);
    outerBox->setContentsMargins(0, 0, 0, 0);
    outerBox->setSpacing(0);

    this->contentBox_->setContentsMargins(8, 6, 8, 6);
    this->contentBox_->setSpacing(3);

    this->headerRow_->setSpacing(4);

    this->headerRow_->addWidget(this->headerLabel_);
    this->headerRow_->addStretch(1);

    this->contentBox_->addLayout(this->headerRow_);

    this->countdownLabel_->setStyleSheet(MUTED_STYLE);
    this->countdownLabel_->hide();

    outerBox->addLayout(this->contentBox_);

    // 1px bottom border - separates the banner from the chat view below
    auto *bottomBorder = new QWidget(this);
    bottomBorder->setFixedHeight(1);
    bottomBorder->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    bottomBorder->setAutoFillBackground(true);
    {
        QPalette pal = bottomBorder->palette();
        pal.setColor(QPalette::Window, pal.color(QPalette::Mid));
        bottomBorder->setPalette(pal);
    }
    outerBox->addWidget(bottomBorder);
}

void SplitBanner::paintEvent(QPaintEvent *event)
{
    QPainter painter(this);
    auto *theme = getTheme();

    // Fill background (same color as the split header above)
    painter.fillRect(event->rect(), theme->splits.header.background);

    // Draw 1px top border
    painter.setPen(theme->splits.header.border);
    painter.drawLine(0, 0, this->width() - 1, 0);
}

void SplitBanner::scaleChangedEvent(float newScale)
{
    QFont headerFont = this->headerLabel_->font();
    headerFont.setPointSizeF(9.5F * newScale);
    this->headerLabel_->setFont(headerFont);
    this->countdownLabel_->setFont(headerFont);
}

void SplitBanner::mousePressEvent(QMouseEvent *event)
{
    // ignore to disable the parent's right click menu
}

}  // namespace chatterino
