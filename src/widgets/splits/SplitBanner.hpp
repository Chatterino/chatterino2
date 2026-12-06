// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#pragma once

#include "widgets/BaseWidget.hpp"

class QHBoxLayout;
class QLabel;
class QVBoxLayout;

namespace chatterino {

/// Base for banners shown between the split header and the chat view.
class SplitBanner : public BaseWidget
{
    Q_OBJECT

public:
    explicit SplitBanner(QWidget *parent = nullptr);

protected:
    static constexpr auto MUTED_STYLE = "color: #adadb8;";

    void scaleChangedEvent(float newScale) override;
    void mousePressEvent(QMouseEvent *event) override;
    void paintEvent(QPaintEvent *event) override;

    QVBoxLayout *contentBox_ = nullptr;

    // Header row: [headerLabel_] ... [widgets added by the subclass]
    QHBoxLayout *headerRow_ = nullptr;
    QLabel *headerLabel_ = nullptr;

    /// Hidden by default and not placed in a layout - subclasses add it to the
    /// row they want.
    QLabel *countdownLabel_ = nullptr;
};

}  // namespace chatterino
