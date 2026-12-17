// SPDX-FileCopyrightText: 2024 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#include "widgets/helper/MessageView.hpp"

#include "Application.hpp"
#include "controllers/emotes/EmoteController.hpp"
#include "messages/layouts/MessageLayout.hpp"
#include "messages/layouts/MessageLayoutElement.hpp"
#include "messages/MessageElement.hpp"
#include "messages/Selection.hpp"
#include "providers/colors/ColorProvider.hpp"
#include "singletons/helper/GifTimer.hpp"
#include "singletons/Theme.hpp"
#include "singletons/WindowManager.hpp"

#include <QApplication>
#include <QClipboard>
#include <QKeyEvent>
#include <QKeySequence>
#include <QMouseEvent>
#include <QPainter>

namespace {

using namespace chatterino;

const MessageElementFlags MESSAGE_FLAGS{
    MessageElementFlag::Text,
    MessageElementFlag::EmojiAll,
    MessageElementFlag::EmoteText,
};

}  // namespace

namespace chatterino {

MessageView::MessageView() = default;
MessageView::~MessageView() = default;

void MessageView::createMessageLayout()
{
    this->selection_ = {};
    this->selecting_ = false;
    this->gifConnection_ = pajlada::Signals::ScopedConnection{};
    this->gifConnected_ = false;

    if (this->message_ == nullptr)
    {
        this->messageLayout_.reset();
        return;
    }

    this->messageLayout_ = std::make_unique<MessageLayout>(this->message_);
}

void MessageView::setMessage(const MessagePtr &message)
{
    if (!message)
    {
        return;
    }

    this->fullMessageFlags_.reset();
    this->updateColors();

    auto singleLineMessage = std::make_shared<Message>();
    singleLineMessage->elements.emplace_back(
        std::make_unique<SingleLineTextElement>(
            message->messageText, MESSAGE_FLAGS, MessageColor::Type::System,
            FontStyle::ChatMediumSmall));
    this->message_ = std::move(singleLineMessage);
    this->createMessageLayout();
    this->layoutMessage();
}

void MessageView::setFullMessage(const MessagePtr &message,
                                 MessageElementFlags flags)
{
    this->fullMessageFlags_ = flags;
    this->updateColors();
    this->message_ = message;
    this->createMessageLayout();
    this->layoutMessage();
    this->update();
}

void MessageView::setSelectable(bool selectable)
{
    this->selectable_ = selectable;
    this->selecting_ = false;
    this->selection_ = {};
    this->setFocusPolicy(selectable ? Qt::StrongFocus : Qt::NoFocus);
    this->update();
}

void MessageView::clearMessage()
{
    this->setMessage(nullptr);
}

void MessageView::setWidth(int width)
{
    if (this->width_ != width)
    {
        this->width_ = width;
        this->layoutMessage();
    }
}

void MessageView::paintEvent(QPaintEvent * /*event*/)
{
    if (!this->messageLayout_)
    {
        return;
    }

    QPainter painter(this);

    auto ctx = MessagePaintContext{
        .painter = painter,
        .selection = this->selection_,
        .colorProvider = ColorProvider::instance(),
        .messageColors = this->messageColors_,
        .preferences = this->messagePreferences_,

        .canvasWidth = this->width_,
        .isMentions = false,

        .y = 0,
        .messageIndex = 0,
        .isLastReadMessage = false,
    };

    const auto result = this->messageLayout_->paint(ctx);
    if (result.hasAnimatedElements && !this->gifConnected_)
    {
        this->gifConnection_ =
            getApp()->getEmotes()->getGIFTimer()->signal.connect([this] {
                this->update();
            });
        this->gifConnected_ = true;
    }
}

void MessageView::keyPressEvent(QKeyEvent *event)
{
    if (this->selectable_ && this->messageLayout_)
    {
        if (event->matches(QKeySequence::Copy) && !this->selection_.isEmpty())
        {
            QString text;
            this->messageLayout_->addSelectionText(
                text,
                static_cast<uint32_t>(this->selection_.selectionMin.charIndex),
                static_cast<uint32_t>(this->selection_.selectionMax.charIndex));
            QApplication::clipboard()->setText(text);
            return;
        }
        if (event->matches(QKeySequence::SelectAll))
        {
            this->selection_ = {
                SelectionItem{0, 0},
                SelectionItem{0, this->messageLayout_->getLastCharacterIndex()},
            };
            this->update();
            return;
        }
    }
    BaseWidget::keyPressEvent(event);
}

void MessageView::mousePressEvent(QMouseEvent *event)
{
    if (this->selectable_ && this->messageLayout_ &&
        event->button() == Qt::LeftButton)
    {
        const SelectionItem item{
            0, this->messageLayout_->getSelectionIndex(event->position())};
        this->selection_ = {item, item};
        this->selecting_ = true;
        this->setFocus();
        this->update();
        event->accept();
        return;
    }
    BaseWidget::mousePressEvent(event);
}

void MessageView::mouseMoveEvent(QMouseEvent *event)
{
    if (this->selecting_ && this->messageLayout_)
    {
        this->selection_ = {
            this->selection_.start,
            SelectionItem{
                0, this->messageLayout_->getSelectionIndex(event->position())},
        };
        this->update();
        event->accept();
        return;
    }
    BaseWidget::mouseMoveEvent(event);
}

void MessageView::mouseReleaseEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton)
    {
        this->selecting_ = false;
    }
    BaseWidget::mouseReleaseEvent(event);
}

void MessageView::updateColors()
{
    this->messageColors_.applyTheme(getTheme(), false, 255);
    if (!this->fullMessageFlags_)
    {
        this->messageColors_.regularBg = getTheme()->splits.input.background;
    }
}

void MessageView::themeChangedEvent()
{
    this->updateColors();
    if (this->messageLayout_)
    {
        this->messageLayout_->invalidateBuffer();
    }
}

void MessageView::scaleChangedEvent(float newScale)
{
    (void)newScale;

    this->layoutMessage();
}

void MessageView::layoutMessage()
{
    if (this->messageLayout_ == nullptr)
    {
        return;
    }

    bool updateRequired = this->messageLayout_->layout(
        {
            .messageColors = this->messageColors_,
            .flags = this->fullMessageFlags_.value_or(MESSAGE_FLAGS),
            .width = this->width_,
            .scale = this->scale(),
            .imageScale =
                this->scale() * static_cast<float>(this->devicePixelRatio()),
        },
        false);

    if (updateRequired)
    {
        this->setFixedSize(this->width_, this->messageLayout_->getHeight());
        this->update();
    }
}

}  // namespace chatterino
