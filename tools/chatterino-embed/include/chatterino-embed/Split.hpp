// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#pragma once

#include <chatterino-embed/Config.hpp>
#include <QWidget>

class QByteArray;
class QByteArrayView;
class QString;
class QJsonObject;

namespace chatterino {

class Split;

namespace embed {

class CHATTERINO_EMBED_EXPORT Split : public QWidget
{
    Q_OBJECT

public:
    /// Create a new split widget.
    ///
    /// This requires that an `App` instance is alive.
    Split(QWidget *parent = nullptr);

    void deserializeData(QByteArrayView data);
    QByteArray serializeData();

    QString channelName() const;

Q_SIGNALS:
    void closeRequested();
    void channelChanged();

protected:
    void resizeEvent(QResizeEvent *event) override;

private:
    chatterino::Split *split_;
};

}  // namespace embed
}  // namespace chatterino
