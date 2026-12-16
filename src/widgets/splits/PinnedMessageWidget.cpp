// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#include "widgets/splits/PinnedMessageWidget.hpp"

#include "Application.hpp"
#include "controllers/accounts/AccountController.hpp"
#include "controllers/emotes/EmoteController.hpp"
#include "messages/layouts/MessageLayout.hpp"
#include "messages/layouts/MessageLayoutContext.hpp"
#include "messages/Message.hpp"
#include "messages/MessageBuilder.hpp"
#include "messages/Selection.hpp"
#include "providers/colors/ColorProvider.hpp"
#include "providers/twitch/api/Helix.hpp"
#include "providers/twitch/TwitchAccount.hpp"
#include "providers/twitch/TwitchChannel.hpp"
#include "singletons/helper/GifTimer.hpp"
#include "singletons/Settings.hpp"
#include "singletons/Theme.hpp"
#include "util/FormatTime.hpp"
#include "widgets/buttons/DrawnButton.hpp"

#include <pajlada/signals/scoped-connection.hpp>
#include <QApplication>
#include <QClipboard>
#include <QKeyEvent>
#include <QKeySequence>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QResizeEvent>
#include <QScrollArea>
#include <QShowEvent>
#include <QTimer>

using namespace std::chrono_literals;
using namespace Qt::Literals;

#include <chrono>
#include <memory>
#include <optional>

namespace chatterino {

namespace {

const MessageElementFlags PINNED_MESSAGE_FLAGS{
    MessageElementFlag::Username, MessageElementFlag::Text,
    MessageElementFlag::EmojiAll, MessageElementFlag::Emote,
    MessageElementFlag::Badges,
};

}  // namespace

class PinnedMessageBody final : public BaseWidget
{
public:
    explicit PinnedMessageBody(QWidget *parent)
        : BaseWidget(parent)
    {
        this->setFocusPolicy(Qt::StrongFocus);
        this->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
        this->messageColors_.applyTheme(getTheme(), false, 255);
    }

    void setMessage(const MessagePtr &message)
    {
        this->gifTimerConnection_ = pajlada::Signals::ScopedConnection{};
        this->gifTimerConnected_ = false;
        this->messageLayout_ =
            message ? std::make_unique<MessageLayout>(message) : nullptr;
        this->selection_ = {};
        this->layoutMessage(this->width());
    }

    void setWidth(int width)
    {
        if (this->width() != width)
        {
            this->resize(width, this->height());
        }
        else
        {
            this->layoutMessage(width);
        }
    }

    QSize sizeHint() const override
    {
        return {this->width(),
                this->messageLayout_ ? this->messageLayout_->getHeight() : 1};
    }

protected:
    void paintEvent(QPaintEvent * /*event*/) override
    {
        if (!this->messageLayout_)
        {
            return;
        }

        QPainter painter(this);
        auto context = MessagePaintContext{
            .painter = painter,
            .selection = this->selection_,
            .colorProvider = ColorProvider::instance(),
            .messageColors = this->messageColors_,
            .preferences = this->messagePreferences_,
            .canvasWidth = this->width(),
            .isMentions = false,
            .y = 0,
            .messageIndex = 0,
            .isLastReadMessage = false,
        };
        const auto result = this->messageLayout_->paint(context);
        if (result.hasAnimatedElements && !this->gifTimerConnected_)
        {
            this->gifTimerConnection_ =
                getApp()->getEmotes()->getGIFTimer()->signal.connect([this] {
                    this->update();
                });
            this->gifTimerConnected_ = true;
        }
    }

    void resizeEvent(QResizeEvent *event) override
    {
        BaseWidget::resizeEvent(event);
        this->layoutMessage(event->size().width());
    }

    void keyPressEvent(QKeyEvent *event) override
    {
        if (event->matches(QKeySequence::Copy))
        {
            this->copySelection();
            return;
        }
        if (event->matches(QKeySequence::SelectAll) && this->messageLayout_)
        {
            const auto end = this->messageLayout_->getLastCharacterIndex();
            this->selection_ = {
                SelectionItem{0, 0},
                SelectionItem{0, end},
            };
            this->update();
            return;
        }
        BaseWidget::keyPressEvent(event);
    }

    void mousePressEvent(QMouseEvent *event) override
    {
        if (event->button() == Qt::LeftButton && this->messageLayout_)
        {
            this->setFocus();
            const auto index =
                this->messageLayout_->getSelectionIndex(event->position());
            this->selection_ = {
                SelectionItem{0, index},
                SelectionItem{0, index},
            };
            this->dragging_ = true;
            this->update();
            event->accept();
            return;
        }
        BaseWidget::mousePressEvent(event);
    }

    void mouseMoveEvent(QMouseEvent *event) override
    {
        if (this->dragging_ && this->messageLayout_)
        {
            const auto index =
                this->messageLayout_->getSelectionIndex(event->position());
            this->selection_ = {
                this->selection_.start,
                SelectionItem{0, index},
            };
            this->update();
            event->accept();
            return;
        }
        BaseWidget::mouseMoveEvent(event);
    }

    void mouseReleaseEvent(QMouseEvent *event) override
    {
        if (event->button() == Qt::LeftButton)
        {
            this->dragging_ = false;
        }
        BaseWidget::mouseReleaseEvent(event);
    }

    void themeChangedEvent() override
    {
        this->messageColors_.applyTheme(getTheme(), false, 255);
        if (this->messageLayout_)
        {
            this->messageLayout_->invalidateBuffer();
        }
        this->update();
    }

    void scaleChangedEvent(float newScale) override
    {
        BaseWidget::scaleChangedEvent(newScale);
        this->layoutMessage(this->width());
    }

private:
    void layoutMessage(int width)
    {
        if (!this->messageLayout_ || width <= 0)
        {
            return;
        }

        if (this->messageLayout_->layout(
                {
                    .messageColors = this->messageColors_,
                    .flags = PINNED_MESSAGE_FLAGS,
                    .width = width,
                    .scale = this->scale(),
                    .imageScale = this->scale() *
                                  static_cast<float>(this->devicePixelRatio()),
                },
                false))
        {
            this->setFixedHeight(this->messageLayout_->getHeight());
            this->updateGeometry();
            this->update();
        }
    }

    void copySelection()
    {
        if (!this->messageLayout_ || this->selection_.isEmpty())
        {
            return;
        }

        QString text;
        const auto from =
            static_cast<uint32_t>(this->selection_.selectionMin.charIndex);
        const auto to =
            static_cast<uint32_t>(this->selection_.selectionMax.charIndex);
        this->messageLayout_->addSelectionText(text, from, to);
        QApplication::clipboard()->setText(text);
    }

    std::unique_ptr<MessageLayout> messageLayout_;
    MessageColors messageColors_;
    MessagePreferences messagePreferences_;
    Selection selection_;
    pajlada::Signals::ScopedConnection gifTimerConnection_;
    bool dragging_ = false;
    bool gifTimerConnected_ = false;
};

PinnedMessageWidget::PinnedMessageWidget(QWidget *parent)
    : SplitBanner(parent)
    , menuButton_(new DrawnButton(DrawnButton::Symbol::Kebab, {}, this))
    , messageScrollArea_(new QScrollArea(this))
    , messageBody_(new PinnedMessageBody(this))
    , progressTimer_(new QTimer(this))
    , autoHideTimer_(new QTimer(this))
{
    // Header row: "Pinned by <user>"  [⋮]
    this->menuButton_->setScaleIndependentSize(28, 28);
    this->menuButton_->setToolTip(u"Mod options"_s);
    this->menuButton_->setMenu(this->buildModMenu());
    this->menuButton_->hide();
    this->headerLabel_->setStyleSheet(MUTED_STYLE);
    this->headerRow_->addWidget(this->countdownLabel_);
    this->headerRow_->addWidget(this->menuButton_);

    getSettings()->showTimestamps.connect(
        [this] {
            this->updateHeader();
        },
        this->settingsHolder_, false);
    getSettings()->timestampFormat.connect(
        [this] {
            this->updateHeader();
        },
        this->settingsHolder_, false);

    // Message body
    this->messageScrollArea_->setWidgetResizable(true);
    this->messageScrollArea_->setHorizontalScrollBarPolicy(
        Qt::ScrollBarAlwaysOff);
    this->messageScrollArea_->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    this->messageScrollArea_->setFrameShape(QFrame::NoFrame);
    this->messageScrollArea_->setFocusPolicy(Qt::NoFocus);
    this->messageScrollArea_->setStyleSheet(
        "QScrollArea { background: transparent; } "
        "QScrollArea > QWidget > QWidget { background: transparent; }");
    this->messageScrollArea_->viewport()->setAutoFillBackground(false);
    this->messageScrollArea_->setSizePolicy(QSizePolicy::Expanding,
                                            QSizePolicy::Fixed);
    this->messageScrollArea_->setWidget(this->messageBody_);
    this->contentBox_->addWidget(this->messageScrollArea_);

    // Countdown timer (fires every second)
    this->progressTimer_->setInterval(1s);
    QObject::connect(this->progressTimer_, &QTimer::timeout, this, [this] {
        this->tickProgress();
    });

    // auto-hide timer
    this->autoHideTimer_->setSingleShot(true);
    QObject::connect(this->autoHideTimer_, &QTimer::timeout, this, [this] {
        if (!this->userToggled_)
        {
            this->hide();
        }
    });

    this->scaleChangedEvent(this->scale());
    this->hide();
}

void PinnedMessageWidget::tickProgress()
{
    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    const qint64 endsMs = this->pinEndsAt_.toMSecsSinceEpoch();

    if (nowMs >= endsMs)
    {
        this->progressTimer_->stop();
        this->countdownLabel_->hide();
        if (this->channel_)
        {
            this->channel_->clearPinnedMessage();
        }
        return;
    }

    const auto remaining = std::chrono::milliseconds(endsMs - nowMs);
    this->countdownLabel_->setText(
        u"\u23F1 %1"_s.arg(formatCountdown(remaining)));
    this->countdownLabel_->show();
}

void PinnedMessageWidget::setChannel(TwitchChannel *channel)
{
    this->signalHolder_.clear();
    this->channel_ = channel;
    this->userToggled_ = false;
    this->autoHideTimer_->stop();

    if (channel)
    {
        this->signalHolder_.managedConnect(channel->pinnedMessageChanged,
                                           [this] {
                                               this->userToggled_ = false;
                                               this->refresh();
                                           });
        this->signalHolder_.managedConnect(channel->userStateChanged, [this] {
            this->refresh();
        });
        const auto refreshForPinnedMessage = [this](const MessagePtr &message) {
            const auto *pin =
                this->channel_ ? this->channel_->getPinnedMessage() : nullptr;
            if (pin && message && message->id == pin->messageID)
            {
                this->refresh();
                return true;
            }
            return false;
        };
        this->signalHolder_.managedConnect(
            channel->messageAppended,
            [refreshForPinnedMessage](MessagePtr &message,
                                      std::optional<MessageFlags>) {
                refreshForPinnedMessage(message);
            });
        this->signalHolder_.managedConnect(
            channel->messagesAddedAtStart,
            [refreshForPinnedMessage](std::vector<MessagePtr> &messages) {
                for (const auto &message : messages)
                {
                    if (refreshForPinnedMessage(message))
                    {
                        break;
                    }
                }
            });
    }

    this->refresh();
}

std::unique_ptr<QMenu> PinnedMessageWidget::buildModMenu()
{
    auto menu = std::make_unique<QMenu>(this);

    menu->addAction(u"Unpin this Message"_s, this, [this] {
        if (this->channel_)
        {
            this->channel_->unpinCurrentMessage();
        }
    });

    auto *unpinAfterMenu = menu->addMenu(u"Unpin After"_s);

    const auto addDuration = [&](const QString &label,
                                 std::optional<std::chrono::seconds> duration) {
        unpinAfterMenu->addAction(label, this, [this, duration] {
            if (!this->channel_)
            {
                return;
            }
            const auto *pin = this->channel_->getPinnedMessage();
            if (!pin)
            {
                return;
            }
            auto currentAccount = getApp()->getAccounts()->twitch.getCurrent();
            if (!currentAccount || currentAccount->isAnon())
            {
                return;
            }
            this->channel_->updatePinnedMessageAs(
                pin->messageID, duration, *currentAccount, pin->messageText);
        });
    };

    addDuration(u"1 minute"_s, 1min);
    addDuration(u"5 minutes"_s, 5min);
    addDuration(u"10 minutes"_s, 10min);
    addDuration(u"20 minutes"_s, 20min);
    addDuration(u"30 minutes"_s, 30min);
    unpinAfterMenu->addSeparator();
    addDuration(u"End of stream"_s, std::nullopt);

    menu->addSeparator();

    menu->addAction(u"Hide for Yourself"_s, this, [this] {
        this->hide();
    });

    return menu;
}

void PinnedMessageWidget::refresh()
{
    if (!this->channel_)
    {
        this->progressTimer_->stop();
        this->autoHideTimer_->stop();
        this->userToggled_ = false;
        this->hide();
        return;
    }

    const auto *pin = this->channel_->getPinnedMessage();
    if (!pin)
    {
        this->progressTimer_->stop();
        this->autoHideTimer_->stop();
        this->userToggled_ = false;
        this->hide();
        return;
    }

    this->updateHeader();

    this->messageBody_->setMessage(
        MessageBuilder::makePinnedMessageBody(*this->channel_, *pin));
    this->updateMessageHeight();

    this->progressTimer_->stop();
    this->countdownLabel_->hide();
    if (pin->endsAt.has_value() && pin->endsAt->isValid())
    {
        this->pinEndsAt_ = *pin->endsAt;
        this->tickProgress();  // set initial text immediately
        this->progressTimer_->start();
    }

    const bool isMod = this->channel_->hasModRights();
    this->menuButton_->setVisible(isMod);

    this->show();
    this->updateMessageHeightIfNeeded();

    this->autoHideTimer_->stop();
    if (!getSettings()->alwaysShowPinnedMessage && !this->userToggled_)
    {
        this->autoHideTimer_->start(30s);
    }
}

void PinnedMessageWidget::updateHeader()
{
    if (!this->channel_)
    {
        return;
    }

    const auto *pin = this->channel_->getPinnedMessage();
    if (!pin)
    {
        return;
    }

    const auto mode = static_cast<UsernameDisplayMode>(
        getSettings()->usernameDisplayMode.getValue());
    auto text = u"\U0001F4CC Pinned by %1"_s.arg(
        pin->pinnedBy.formatted(mode).toHtmlEscaped());
    if (getSettings()->showTimestamps && pin->startsAt.isValid())
    {
        text += u" \u00B7 %1"_s.arg(pin->startsAt.toLocalTime().toString(
            getSettings()->timestampFormat));
    }
    this->headerLabel_->setText(text);
}

void PinnedMessageWidget::toggleUserPinned()
{
    if (this->isVisible())
    {
        this->userToggled_ = false;
        this->autoHideTimer_->stop();
        this->hide();
    }
    else
    {
        this->userToggled_ = true;
        this->autoHideTimer_->stop();
        this->show();
        this->updateMessageHeightIfNeeded();
    }
}

void PinnedMessageWidget::updateMessageHeight()
{
    if (!this->messageBody_ || !this->messageScrollArea_)
    {
        return;
    }

    this->lastViewportWidth_ = this->messageScrollArea_->viewport()->width();
    this->messageBody_->setWidth(this->lastViewportWidth_);
    int contentH = this->messageBody_->sizeHint().height();
    if (contentH <= 0)
    {
        contentH = 1;
    }

    // Size to content, but never taller than the cap.
    this->messageScrollArea_->setFixedHeight(
        qBound(1, contentH, this->messageMaxHeight_));
}

void PinnedMessageWidget::updateMessageHeightIfNeeded()
{
    if (this->lastViewportWidth_ !=
        this->messageScrollArea_->viewport()->width())
    {
        this->updateMessageHeight();
    }
}

void PinnedMessageWidget::resizeEvent(QResizeEvent *event)
{
    SplitBanner::resizeEvent(event);
    this->updateMessageHeight();
}

void PinnedMessageWidget::showEvent(QShowEvent *event)
{
    SplitBanner::showEvent(event);
    this->visibilityChanged.invoke();
}

void PinnedMessageWidget::hideEvent(QHideEvent *event)
{
    SplitBanner::hideEvent(event);
    this->visibilityChanged.invoke();
}

void PinnedMessageWidget::scaleChangedEvent(float newScale)
{
    SplitBanner::scaleChangedEvent(newScale);

    this->messageMaxHeight_ = int(110 * newScale);
    this->updateMessageHeight();
}

}  // namespace chatterino
