// SPDX-FileCopyrightText: 2017 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#include "widgets/splits/SplitInput.hpp"

#include "Application.hpp"
#include "common/enums/MessageOverflow.hpp"
#include "common/QLogging.hpp"
#include "controllers/commands/CommandController.hpp"
#include "controllers/hotkeys/HotkeyController.hpp"
#include "controllers/spellcheck/SpellChecker.hpp"
#include "messages/Link.hpp"
#include "messages/Message.hpp"
#include "providers/twitch/TwitchChannel.hpp"
#include "providers/twitch/TwitchCommon.hpp"
#include "providers/twitch/TwitchIrcServer.hpp"
#include "singletons/Fonts.hpp"
#include "singletons/ImageUploader.hpp"
#include "singletons/Settings.hpp"
#include "singletons/Theme.hpp"
#include "util/Helpers.hpp"
#include "util/LayoutCreator.hpp"
#include "util/PostToThread.hpp"
#include "widgets/buttons/LabelButton.hpp"
#include "widgets/buttons/SvgButton.hpp"
#include "widgets/dialogs/EmotePopup.hpp"
#include "widgets/helper/ChannelView.hpp"
#include "widgets/helper/CmdDeleteKeyFilter.hpp"
#include "widgets/helper/MessageView.hpp"
#include "widgets/helper/ResizingTextEdit.hpp"
#include "widgets/Notebook.hpp"
#include "widgets/Scrollbar.hpp"
#include "widgets/splits/InputCompletionPopup.hpp"
#include "widgets/splits/InputHighlighter.hpp"
#include "widgets/splits/Split.hpp"
#include "widgets/splits/SplitContainer.hpp"

#include <QCompleter>
#include <QMessageBox>
#include <QPainter>
#include <QPushButton>
#include <QSignalBlocker>
#include <qwindow.h>

#include <algorithm>
#include <functional>
#include <ranges>
#include <utility>

using namespace Qt::Literals;

namespace chatterino {

namespace {

// Current function: https://www.desmos.com/calculator/vdyamchjwh
qreal highlightEasingFunction(qreal progress)
{
    if (progress <= 0.1)
    {
        return 1.0 - pow(10.0 * progress, 3.0);
    }
    return 1.0 + pow((20.0 / 9.0) * (0.5 * progress - 0.5), 3.0);
}

class BackwardsSearchLineEdit : public QLineEdit
{
    Q_OBJECT

public:
    BackwardsSearchLineEdit(QWidget *parent = nullptr)
        : QLineEdit(parent)
    {
    }

Q_SIGNALS:
    void onFocusOut();

protected:
    void focusOutEvent(QFocusEvent * /* event */) override
    {
        this->onFocusOut();
    }

    void keyPressEvent(QKeyEvent *event) override
    {
        auto key = event->key();
        bool isEndKey = key == Qt::Key_Escape || key == Qt::Key_Enter ||
                        key == Qt::Key_Tab || key == Qt::Key_Backtab;
        if (!event->modifiers().testFlag(Qt::ControlModifier) && isEndKey)
        {
            this->clearFocus();
            return;
        }
        QLineEdit::keyPressEvent(event);
    }
};

}  // namespace

SplitInput::SplitInput(Split *_chatWidget, bool enableInlineReplying)
    : SplitInput(_chatWidget, _chatWidget, _chatWidget->view_,
                 enableInlineReplying)
{
}

SplitInput::SplitInput(QWidget *parent, Split *_chatWidget,
                       ChannelView *_channelView, bool enableInlineReplying)
    : BaseWidget(parent)
    , split_(_chatWidget)
    , channelView_(_channelView)
    , enableInlineReplying_(enableInlineReplying)
    , backgroundColorAnimation(this, "backgroundColor"_ba)
{
    this->installEventFilter(this);
    this->initLayout();

    // The textEdit's signal will be destroyed before this SplitInput is
    // destroyed, so we can safely ignore this signal's connection.
    std::ignore = this->ui_.textEdit->imagePasted.connect(
        [this](const QMimeData *source) {
            this->handleImagePaste(source);
        });

    auto *completer =
        new QCompleter(this->split_->getChannel()->completionModel);
    this->ui_.textEdit->setCompleter(completer);

    // NOLINTNEXTLINE(cppcoreguidelines-prefer-member-initializer)
    auto *spellChecker = getApp()->getSpellChecker();
    this->inputHighlighter = new InputHighlighter(*spellChecker, this);
    this->inputHighlighter->setChannel(this->split_->getChannel());

    this->signalHolder_.managedConnect(this->split_->channelChanged, [this] {
        auto channel = this->split_->getChannel();
        auto *completer = new QCompleter(channel->completionModel);
        this->ui_.textEdit->setCompleter(completer);
        this->inputHighlighter->setChannel(this->split_->getChannel());
    });

    getSettings()->enableSpellChecking.connect(
        [this] {
            this->checkSpellingChanged();
        },
        this->signalHolder_);

    // misc
    this->installTextEditEvents();
    this->addShortcuts();
    // The textEdit's signal will be destroyed before this SplitInput is
    // destroyed, so we can safely ignore this signal's connection.
    std::ignore = this->ui_.textEdit->focusLost.connect([this] {
        this->hideCompletionPopup();
    });
    this->scaleChangedEvent(this->scale());
    this->signalHolder_.managedConnect(getApp()->getHotkeys()->onItemsUpdated,
                                       [this]() {
                                           this->clearShortcuts();
                                           this->addShortcuts();
                                       });

    QEasingCurve curve;
    curve.setCustomType(highlightEasingFunction);
    this->backgroundColorAnimation.setDuration(500);
    this->backgroundColorAnimation.setEasingCurve(curve);
}

void SplitInput::handleImagePaste(const QMimeData *source)
{
    if (!getSettings()->imageUploaderEnabled)
    {
        return;
    }

    auto channel = this->split_->getChannel();
    auto *imageUploader = getApp()->getImageUploader();

    auto images = ImageUploader::getImages(source);
    if (!images.has_value())
    {
        channel->addSystemMessage(
            QString("An error occurred trying to process your image: %1")
                .arg(images.error()));
        return;
    }

    assert(!images->empty());

    if (getSettings()->askOnImageUpload.getValue())
    {
        QMessageBox msgBox(this->window());
        msgBox.setWindowTitle("Chatterino");
        msgBox.setText("Image upload");
        msgBox.setInformativeText(
            "You are uploading an image to a 3rd party service not in "
            "control of the Chatterino team. You may not be able to "
            "remove the image from the site. Are you okay with this?");
        auto *cancel = msgBox.addButton(QMessageBox::Cancel);
        auto *yes = msgBox.addButton(QMessageBox::Yes);
        auto *yesDontAskAgain =
            msgBox.addButton("Yes, don't ask again", QMessageBox::YesRole);

        msgBox.setDefaultButton(QMessageBox::Yes);

        msgBox.exec();

        auto *clickedButton = msgBox.clickedButton();
        if (clickedButton == yesDontAskAgain)
        {
            getSettings()->askOnImageUpload.setValue(false);
        }
        else if (clickedButton == yes)
        {
            // Continue with image upload
        }
        else if (clickedButton == cancel)
        {
            // Not continuing with image upload
            return;
        }
        else
        {
            // An unknown "button" was pressed - handle it as if cancel was pressed
            // cancel is already handled as the "escape" option, so this should never happen
            qCWarning(chatterinoImageuploader)
                << "Unhandled button pressed:" << clickedButton;
            return;
        }
    }

    QPointer<ResizingTextEdit> edit = this->ui_.textEdit;
    imageUploader->upload(std::move(images.value()), channel, edit);
}

void SplitInput::initLayout()
{
    auto *app = getApp();
    LayoutCreator<SplitInput> layoutCreator(this);

    auto layout =
        layoutCreator.setLayoutType<QVBoxLayout>().withoutMargin().assign(
            &this->ui_.vbox);
    layout->setSpacing(0);
    this->applyOuterMargin();

    // backwards ui
    {
        auto wrap =
            layout.emplace<QWidget>().assign(&this->ui_.historySearchWrap);
        wrap->setVisible(false);
        wrap->setAutoFillBackground(true);
        auto palette = wrap->palette();
        palette.setColor(QPalette::Base, Qt::transparent);
        palette.setColor(QPalette::Window, getTheme()->splits.input.background);
        wrap->setPalette(palette);

        auto backLayout = wrap.setLayoutType<QHBoxLayout>().withoutMargin();

        backLayout->addSpacing(5);
        auto input = backLayout.emplace<BackwardsSearchLineEdit>().assign(
            &this->ui_.historySearchInput);
        input->setFrame(false);
        input->setPlaceholderText("Search input history...");
        input->setFocusPolicy(Qt::ClickFocus);
        QObject::connect(input.getElement(), &QLineEdit::textChanged, this,
                         [this](const QString &text) {
                             if (this->inHistorySearch)
                             {
                                 this->historySearchQuery = text;
                                 this->refreshHistorySearch(
                                     this->lastHistorySearchBackwards,
                                     this->lastHistorySearchLoop);
                             }
                         });
        QObject::connect(input.getElement(),
                         &BackwardsSearchLineEdit::onFocusOut, this,
                         &SplitInput::stopHistorySearchIfNecessary);
        backLayout->setStretch(0, 1);
        backLayout->addSpacing(5);

        auto label =
            backLayout.emplace<QLabel>().assign(&this->ui_.historySearchLabel);
        label->setFrameStyle(QFrame::NoFrame);
        backLayout->addSpacing(5);
    }

    // reply label stuff
    auto replyWrapper =
        layout.emplace<QWidget>().assign(&this->ui_.replyWrapper);
    replyWrapper->setContentsMargins(0, 0, 1, 1);

    auto replyVbox =
        replyWrapper.setLayoutType<QVBoxLayout>().withoutMargin().assign(
            &this->ui_.replyVbox);
    replyVbox->setSpacing(1);

    auto replyHbox =
        replyVbox.emplace<QHBoxLayout>().assign(&this->ui_.replyHbox);

    auto *messageVbox = new QVBoxLayout;
    this->ui_.replyMessage = new MessageView();
    messageVbox->addWidget(this->ui_.replyMessage, 0, Qt::AlignLeft);
    messageVbox->setContentsMargins(10, 0, 0, 0);
    replyVbox->addLayout(messageVbox, 0);

    auto replyLabel = replyHbox.emplace<QLabel>().assign(&this->ui_.replyLabel);
    replyLabel->setAlignment(Qt::AlignLeft);
    replyLabel->setFont(
        app->getFonts()->getFont(FontStyle::ChatMedium, this->scale()));

    replyHbox->addStretch(1);

    auto replyCancelButton = replyHbox
                                 .emplace<SvgButton>(
                                     SvgButton::Src{
                                         .dark = ":/buttons/cancel.svg",
                                         .light = ":/buttons/cancelDark.svg",
                                     },
                                     nullptr, QSize{4, 0})
                                 .assign(&this->ui_.cancelReplyButton);

    replyCancelButton->hide();
    replyLabel->hide();

    auto inputWrapper =
        layout.emplace<QWidget>().assign(&this->ui_.inputWrapper);
    inputWrapper->setContentsMargins(1, 1, 1, 1);

    // hbox for input, right box
    auto hboxLayout =
        inputWrapper.setLayoutType<QHBoxLayout>().withoutMargin().assign(
            &this->ui_.inputHbox);

    // input
    auto textEdit =
        hboxLayout.emplace<ResizingTextEdit>().assign(&this->ui_.textEdit);
    connect(textEdit.getElement(), &ResizingTextEdit::textChanged, this,
            &SplitInput::editTextChanged);
    textEdit->setFrameStyle(QFrame::NoFrame);

    auto *shortcutFilter = new CmdDeleteKeyFilter(this);
    textEdit->installEventFilter(shortcutFilter);

    hboxLayout.emplace<LabelButton>("SEND").assign(&this->ui_.sendButton);
    this->ui_.sendButton->hide();

    QObject::connect(this->ui_.sendButton, &Button::leftClicked, [this] {
        std::vector<QString> arguments;
        this->handleSendMessage(arguments);
    });

    getSettings()->showSendButton.connect(
        [this](const bool value, auto) {
            if (value)
            {
                this->ui_.sendButton->show();
            }
            else
            {
                this->ui_.sendButton->hide();
            }
        },
        this->managedConnections_);

    // right box
    auto box = hboxLayout.emplace<QVBoxLayout>().withoutMargin();
    box->setSpacing(0);
    {
        auto hbox = box.emplace<QHBoxLayout>().withoutMargin();
        this->ui_.textEditLength = new QLabel();
        // Right-align the labels contents
        this->ui_.textEditLength->setAlignment(Qt::AlignRight);
        hbox->addWidget(this->ui_.textEditLength);

        this->ui_.sendWaitStatus = new QLabel();
        this->ui_.sendWaitStatus->setAlignment(Qt::AlignRight);
        this->ui_.sendWaitStatus->setHidden(true);
        hbox->addWidget(this->ui_.sendWaitStatus);

        this->ui_.emoteButton = new SvgButton(
            {
                .dark = ":/buttons/emote.svg",
                .light = ":/buttons/emoteDark.svg",
            },
            nullptr, QSize{6, 3});
        box->addWidget(this->ui_.emoteButton, 0, Qt::AlignRight);
    }

    // ---- misc

    // set edit font
    this->ui_.textEdit->setFont(
        app->getFonts()->getFont(FontStyle::ChatMedium, this->scale()));
    QObject::connect(this->ui_.textEdit, &QTextEdit::cursorPositionChanged,
                     this, &SplitInput::onCursorPositionChanged);
    QObject::connect(this->ui_.textEdit, &QTextEdit::textChanged, this,
                     &SplitInput::onTextChanged);

    this->managedConnections_.managedConnect(app->getFonts()->fontChanged,
                                             [this] {
                                                 this->updateFonts();
                                             });

    // open emote popup
    QObject::connect(this->ui_.emoteButton, &Button::leftClicked, [this] {
        this->openEmotePopup();
    });

    // clear input and remove reply thread
    QObject::connect(this->ui_.cancelReplyButton, &Button::leftClicked, [this] {
        this->setReply(nullptr);
    });

    // Forward selection change signal
    QObject::connect(this->ui_.textEdit, &QTextEdit::copyAvailable,
                     [this](bool available) {
                         if (available)
                         {
                             this->selectionChanged.invoke();
                         }
                     });

    // textEditLength visibility
    getSettings()->showMessageLength.connect(
        [this](const bool &value, auto) {
            // this->ui_.textEditLength->setHidden(!value);
            this->editTextChanged();
        },
        this->managedConnections_);

    // sendWaitStatus visibility
    getSettings()->showSendWaitTimer.connect(
        [this](bool value, const auto &) {
            if (!this->ui_.sendWaitStatus->text().isEmpty())
            {
                this->ui_.sendWaitStatus->setHidden(!value);
            }
        },
        this->managedConnections_);
}

void SplitInput::triggerSelfMessageReceived()
{
    if (this->backgroundColorAnimation.state() != QPropertyAnimation::Stopped)
    {
        this->backgroundColorAnimation.stop();
    }
    this->backgroundColorAnimation.setDirection(QPropertyAnimation::Forward);
    this->backgroundColorAnimation.start();
}

void SplitInput::scaleChangedEvent(float scale)
{
    // update the icon size of the buttons
    this->updateEmoteButton();
    this->updateCancelReplyButton();

    // set maximum height
    if (!this->hidden)
    {
        this->setMaximumHeight(this->scaledMaxHeight());
        if (this->replyTarget_ != nullptr)
        {
            this->ui_.vbox->setSpacing(this->marginForTheme());
        }
    }
    this->updateFonts();
}

void SplitInput::themeChangedEvent()
{
    {
        QPalette palette;
        palette.setColor(QPalette::WindowText, this->theme->splits.input.text);
        this->ui_.textEditLength->setPalette(palette);
        this->ui_.sendWaitStatus->setPalette(palette);
    }

    {
        QPalette palette = this->ui_.historySearchWrap->palette();
        palette.setColor(QPalette::Window, getTheme()->splits.input.background);
        if (!this->historySearchFailed)
        {
            palette.setColor(QPalette::Text, getTheme()->splits.input.text);
            palette.setColor(QPalette::WindowText,
                             getTheme()->splits.input.text);
        }
        this->ui_.historySearchWrap->setPalette(palette);
    }

    // Theme changed, reset current background color
    this->setBackgroundColor(this->theme->splits.input.background);
    this->backgroundColorAnimation.setStartValue(
        this->theme->splits.input.backgroundPulse);
    this->backgroundColorAnimation.setEndValue(
        this->theme->splits.input.background);
    this->backgroundColorAnimation.stop();
    this->updateTextEditPalette();

    if (this->theme->isLightTheme())
    {
        this->ui_.replyLabel->setStyleSheet("color: #333");
    }
    else
    {
        this->ui_.replyLabel->setStyleSheet("color: #ccc");
    }

    // update vbox
    this->applyOuterMargin();
    if (this->replyTarget_ != nullptr)
    {
        this->ui_.vbox->setSpacing(this->marginForTheme());
    }
}

void SplitInput::updateEmoteButton()
{
    auto scale = this->scale();

    this->ui_.emoteButton->setFixedHeight(int(18 * scale));
    // Make button slightly wider so it's easier to click
    this->ui_.emoteButton->setFixedWidth(int(24 * scale));
}

void SplitInput::updateCancelReplyButton()
{
    float scale = this->scale();

    this->ui_.cancelReplyButton->setFixedHeight(int(12 * scale));
    this->ui_.cancelReplyButton->setFixedWidth(int(20 * scale));
}

void SplitInput::openEmotePopup()
{
    if (!this->emotePopup_)
    {
        this->emotePopup_ = new EmotePopup(this);
        this->emotePopup_->setAttribute(Qt::WA_DeleteOnClose);

        // The EmotePopup is closed & destroyed when this is destroyed, meaning it's safe to ignore this connection
        std::ignore =
            this->emotePopup_->linkClicked.connect([this](const Link &link) {
                if (link.type == Link::InsertText)
                {
                    QTextCursor cursor = this->ui_.textEdit->textCursor();
                    QString textToInsert(link.value + " ");

                    // If symbol before cursor isn't space or empty
                    // Then insert space before emote.
                    if (cursor.position() > 0 &&
                        !this->getInputText()[cursor.position() - 1].isSpace())
                    {
                        textToInsert = " " + textToInsert;
                    }
                    this->insertText(textToInsert);
                    this->ui_.textEdit->activateWindow();
                }
            });
    }

    this->emotePopup_->loadChannel(this->split_->getChannel());
    this->emotePopup_->show();
    this->emotePopup_->raise();
    this->emotePopup_->activateWindow();
}

QString SplitInput::handleSendMessage(const std::vector<QString> &arguments)
{
    auto c = this->split_->getChannel();
    if (c == nullptr)
    {
        return "";
    }

    if (!c->isTwitchChannel() || this->replyTarget_ == nullptr)
    {
        // standard message send behavior
        QString message = this->ui_.textEdit->toPlainText();

        message = message.replace('\n', ' ');
        QString sendMessage =
            getApp()->getCommands()->execCommand(message, c, false);

        c->sendMessage(sendMessage);

        this->postMessageSend(message, arguments);
        return "";
    }

    // Reply to message
    auto *tc = dynamic_cast<TwitchChannel *>(c.get());
    if (!tc)
    {
        // this should not fail
        return "";
    }

    QString message = this->ui_.textEdit->toPlainText();

    if (this->enableInlineReplying_)
    {
        // Remove @username prefix that is inserted when doing inline replies
        message.remove(0, this->replyTarget_->displayName.length() +
                              1);  // remove "@username"

        if (!message.isEmpty() && message.at(0) == ' ')
        {
            message.remove(0, 1);  // remove possible space
        }
    }

    message = message.replace('\n', ' ');
    QString sendMessage =
        getApp()->getCommands()->execCommand(message, c, false);

    // Reply within TwitchChannel
    tc->sendReply(sendMessage, this->replyTarget_->id);

    this->postMessageSend(message, arguments);
    return "";
}

void SplitInput::postMessageSend(const QString &message,
                                 const std::vector<QString> &arguments)
{
    // don't add duplicate messages and empty message to message history
    if ((this->prevMsg_.isEmpty() || !this->prevMsg_.endsWith(message)) &&
        !message.trimmed().isEmpty())
    {
        this->prevMsg_.append(message);
    }

    if (arguments.empty() || arguments.at(0) != "keepInput")
    {
        this->clearInput();
    }
    this->prevIndex_ = this->prevMsg_.size();
}

int SplitInput::scaledMaxHeight() const
{
    if (this->replyTarget_ != nullptr)
    {
        // give more space for showing the message being replied to
        return int(250 * this->scale());
    }
    else
    {
        return int(150 * this->scale());
    }
}

void SplitInput::addShortcuts()
{
    HotkeyController::HotkeyMap actions{
        {"cancelReply",
         [this](const std::vector<QString> &) -> QString {
             if (this->replyTarget_ != nullptr)
             {
                 this->setReply(nullptr);
             }
             return {};
         }},
        {"cursorToStart",
         [this](const std::vector<QString> &arguments) -> QString {
             this->stopHistorySearchIfNecessary();

             if (arguments.size() != 1)
             {
                 qCWarning(chatterinoHotkeys)
                     << "Invalid cursorToStart arguments. Argument 0: select "
                        "(\"withSelection\" or \"withoutSelection\")";
                 return "Invalid cursorToStart arguments. Argument 0: select "
                        "(\"withSelection\" or \"withoutSelection\")";
             }
             QTextCursor cursor = this->ui_.textEdit->textCursor();
             auto place = QTextCursor::Start;
             const auto &stringTakeSelection = arguments.at(0);
             bool select{};
             if (stringTakeSelection == "withSelection")
             {
                 select = true;
             }
             else if (stringTakeSelection == "withoutSelection")
             {
                 select = false;
             }
             else
             {
                 qCWarning(chatterinoHotkeys)
                     << "Invalid cursorToStart select argument (0)!";
                 return "Invalid cursorToStart select argument (0)!";
             }

             cursor.movePosition(place,
                                 select ? QTextCursor::MoveMode::KeepAnchor
                                        : QTextCursor::MoveMode::MoveAnchor);
             this->ui_.textEdit->setTextCursor(cursor);
             return "";
         }},
        {"cursorToEnd",
         [this](const std::vector<QString> &arguments) -> QString {
             this->stopHistorySearchIfNecessary();

             if (arguments.size() != 1)
             {
                 qCWarning(chatterinoHotkeys)
                     << "Invalid cursorToEnd arguments. Argument 0: select "
                        "(\"withSelection\" or \"withoutSelection\")";
                 return "Invalid cursorToEnd arguments. Argument 0: select "
                        "(\"withSelection\" or \"withoutSelection\")";
             }
             QTextCursor cursor = this->ui_.textEdit->textCursor();
             auto place = QTextCursor::End;
             const auto &stringTakeSelection = arguments.at(0);
             bool select{};
             if (stringTakeSelection == "withSelection")
             {
                 select = true;
             }
             else if (stringTakeSelection == "withoutSelection")
             {
                 select = false;
             }
             else
             {
                 qCWarning(chatterinoHotkeys)
                     << "Invalid cursorToEnd select argument (0)!";
                 return "Invalid cursorToEnd select argument (0)!";
             }

             cursor.movePosition(place,
                                 select ? QTextCursor::MoveMode::KeepAnchor
                                        : QTextCursor::MoveMode::MoveAnchor);
             this->ui_.textEdit->setTextCursor(cursor);
             return "";
         }},
        {"openEmotesPopup",
         [this](const std::vector<QString> &arguments) -> QString {
             (void)arguments;

             this->openEmotePopup();
             return "";
         }},
        {"sendMessage",
         [this](const std::vector<QString> &arguments) -> QString {
             this->stopHistorySearchIfNecessary();
             return this->handleSendMessage(arguments);
         }},
        {"selectReplyTarget",
         [this](const std::vector<QString> &arguments) -> QString {
             if (arguments.size() != 1)
             {
                 return "selectReplyTarget action requires one argument: "
                        "older or newer";
             }
             if (arguments[0] == "older")
             {
                 this->channelView_->navigateReplyTarget(
                     this->replyTarget_, ReplyTargetDirection::Older);
             }
             else if (arguments[0] == "newer")
             {
                 this->channelView_->navigateReplyTarget(
                     this->replyTarget_, ReplyTargetDirection::Newer);
             }
             else
             {
                 return "Unknown reply target direction. Use older or newer";
             }
             return {};
         }},
        {"previousMessage",
         [this](const std::vector<QString> &arguments) -> QString {
             (void)arguments;

             this->stopHistorySearchIfNecessary();

             if (this->prevMsg_.isEmpty() || this->prevIndex_ == 0)
             {
                 return "";
             }

             if (this->prevIndex_ == (this->prevMsg_.size()))
             {
                 this->currMsg_ = this->ui_.textEdit->toPlainText();
             }

             this->prevIndex_--;
             this->ui_.textEdit->setPlainText(
                 this->prevMsg_.at(this->prevIndex_));
             this->ui_.textEdit->resetCompletion();

             QTextCursor cursor = this->ui_.textEdit->textCursor();
             cursor.movePosition(QTextCursor::End);
             this->ui_.textEdit->setTextCursor(cursor);
             this->hideCompletionPopup();

             return "";
         }},
        {"nextMessage",
         [this](const std::vector<QString> &arguments) -> QString {
             (void)arguments;
             this->stopHistorySearchIfNecessary();

             // If user did not write anything before then just do nothing.
             if (this->prevMsg_.isEmpty())
             {
                 return "";
             }
             bool cursorToEnd = true;
             QString message = this->ui_.textEdit->toPlainText();

             if (this->prevIndex_ != (this->prevMsg_.size() - 1) &&
                 this->prevIndex_ != this->prevMsg_.size())
             {
                 this->prevIndex_++;
                 this->ui_.textEdit->setPlainText(
                     this->prevMsg_.at(this->prevIndex_));
                 this->ui_.textEdit->resetCompletion();
             }
             else
             {
                 this->prevIndex_ = this->prevMsg_.size();
                 if (message == this->prevMsg_.at(this->prevIndex_ - 1))
                 {
                     // If user has just come from a message history
                     // Then simply get currMsg_.
                     this->ui_.textEdit->setPlainText(this->currMsg_);
                     this->ui_.textEdit->resetCompletion();
                 }
                 else if (message != this->currMsg_)
                 {
                     // If user are already in current message
                     // And type something new
                     // Then replace currMsg_ with new one.
                     this->currMsg_ = message;
                 }
                 // If user is already in current message
                 // Then don't touch cursos.
                 cursorToEnd =
                     (message == this->prevMsg_.at(this->prevIndex_ - 1));
             }

             if (cursorToEnd)
             {
                 QTextCursor cursor = this->ui_.textEdit->textCursor();
                 cursor.movePosition(QTextCursor::End);
                 this->ui_.textEdit->setTextCursor(cursor);
                 this->hideCompletionPopup();
             }
             return "";
         }},
        {"undo",
         [this](const std::vector<QString> &arguments) -> QString {
             (void)arguments;
             this->stopHistorySearchIfNecessary();

             this->ui_.textEdit->undo();
             return "";
         }},
        {"redo",
         [this](const std::vector<QString> &arguments) -> QString {
             (void)arguments;
             this->stopHistorySearchIfNecessary();

             this->ui_.textEdit->redo();
             return "";
         }},
        {"copy",
         [this](const std::vector<QString> &arguments) -> QString {
             // XXX: this action is unused at the moment, a qt standard shortcut is used instead
             if (arguments.empty())
             {
                 return "copy action takes only one argument: the source "
                        "of the copy \"split\", \"input\" or "
                        "\"auto\". If the source is \"split\", only text "
                        "from the chat will be copied. If it is "
                        "\"splitInput\", text from the input box will be "
                        "copied. Automatic will pick whichever has a "
                        "selection";
             }

             bool copyFromSplit = false;
             const auto &mode = arguments.at(0);
             if (mode == "split")
             {
                 copyFromSplit = true;
             }
             else if (mode == "splitInput")
             {
                 copyFromSplit = false;
             }
             else if (mode == "auto")
             {
                 const auto &cursor = this->ui_.textEdit->textCursor();
                 copyFromSplit = !cursor.hasSelection();
             }

             if (copyFromSplit)
             {
                 this->channelView_->copySelectedText();
             }
             else
             {
                 this->ui_.textEdit->copy();
             }
             return "";
         }},
        {"paste",
         [this](const std::vector<QString> &arguments) -> QString {
             (void)arguments;
             this->stopHistorySearchIfNecessary();

             this->ui_.textEdit->paste();
             return "";
         }},
        {"clear",
         [this](const std::vector<QString> &arguments) -> QString {
             (void)arguments;

             this->clearInput();
             return "";
         }},
        {"selectAll",
         [this](const std::vector<QString> &arguments) -> QString {
             (void)arguments;

             this->ui_.textEdit->selectAll();
             return "";
         }},
        {"selectWord",
         [this](const std::vector<QString> &arguments) -> QString {
             (void)arguments;

             auto cursor = this->ui_.textEdit->textCursor();
             cursor.select(QTextCursor::WordUnderCursor);
             this->ui_.textEdit->setTextCursor(cursor);
             return "";
         }},
        {"incremental-search-history",
         [this](const auto &args) -> QString {
             bool backwards = false;
             bool loop = false;
             if (args.size() >= 2)
             {
                 backwards = args[0] == u"backward"_s;
                 loop = args[1] == u"loop"_s;
             }
             this->startHistorySearch(backwards, loop);
             return {};
         }},
    };

    if (!this->enableInlineReplying_)
    {
        // Disable the hotkey if inline replying is not enabled (i.e. reply popups)
        // The reply thread popup uses the `Popup windows -> Close` hotkey already,
        // and clearing its reply target would leave it open but make subsequent
        // messages send outside the thread
        actions["cancelReply"] = nullptr;
    }

    this->shortcuts_ = getApp()->getHotkeys()->shortcutsForCategory(
        HotkeyCategory::SplitInput, actions, this->parentWidget());
}

bool SplitInput::eventFilter(QObject *obj, QEvent *event)
{
    if (event->type() == QEvent::ShortcutOverride ||
        event->type() == QEvent::Shortcut)
    {
        if (auto *popup = this->inputCompletionPopup_.data())
        {
            if (popup->isVisible() && popup->hasCompletions())
            {
                // Stop shortcut from triggering by saying we will handle it ourselves
                event->accept();

                // Return false means the underlying event isn't stopped, it will continue to propagate
                return false;
            }
        }
    }

    return BaseWidget::eventFilter(obj, event);
}

void SplitInput::installTextEditEvents()
{
    // We can safely ignore this signal's connection because SplitInput owns
    // the textEdit object, so it will always be deleted before SplitInput
    std::ignore =
        this->ui_.textEdit->keyPressed.connect([this](QKeyEvent *event) {
            if (auto *popup = this->inputCompletionPopup_.data())
            {
                if (popup->isVisible())
                {
                    if (popup->eventFilter(nullptr, event))
                    {
                        event->accept();
                        return;
                    }
                }
            }

            // One of the last remaining of it's kind, the copy shortcut.
            // For some bizarre reason Qt doesn't want this key be rebound.
            // TODO(Mm2PL): Revisit in Qt6, maybe something changed?
            if ((event->key() == Qt::Key_C || event->key() == Qt::Key_Insert) &&
                event->modifiers() == Qt::ControlModifier)
            {
                if (this->channelView_->hasSelection())
                {
                    this->channelView_->copySelectedText();
                    event->accept();
                }
            }
        });

    std::ignore = this->ui_.textEdit->contextMenuRequested.connect(
        [this](QMenu *menu, QPoint pos) {
#ifdef CHATTERINO_WITH_SPELLCHECK
            menu->addSeparator();
            auto *spellcheckAction = new QAction("Check spelling", menu);
            spellcheckAction->setCheckable(true);
            spellcheckAction->setChecked(this->shouldCheckSpelling());
            QObject::connect(spellcheckAction, &QAction::toggled, this,
                             [this](bool enabled) {
                                 this->checkSpellingOverride_ = enabled;
                                 this->checkSpellingChanged();
                             });
            menu->addAction(spellcheckAction);

            int nSuggestions = getSettings()->nSpellCheckingSuggestions;
            if (nSuggestions < 0)
            {
                nSuggestions = std::numeric_limits<int>::max();
            }

            if (!this->inputHighlighter || nSuggestions == 0)
            {
                return;
            }

            auto cursorAtPos = this->ui_.textEdit->cursorForPosition(pos);
            QString text = this->ui_.textEdit->toPlainText();
            QStringView word =
                this->inputHighlighter->getWordAt(text, cursorAtPos.position());
            if (!word.isEmpty())
            {
                auto cursor = this->ui_.textEdit->textCursor();
                // Select `word`. `word` is a view into `text`, so we can use
                // the offsets of `word` from the start of `text`.
                cursor.setPosition(
                    static_cast<int>(word.begin() - text.begin()));
                cursor.setPosition(static_cast<int>(word.end() - text.begin()),
                                   QTextCursor::KeepAnchor);

                auto *firstAction = menu->actions().value(0);
                auto suggestions =
                    getApp()->getSpellChecker()->suggestions(word.toString());
                for (const auto &sugg :
                     suggestions | std::views::take(nSuggestions))
                {
                    auto qSugg = QString::fromStdString(sugg);
                    auto *action = new QAction(qSugg, menu);
                    QObject::connect(
                        action, &QAction::triggered, this,
                        [this, qSugg, cursor]() mutable {
                            cursor.insertText(qSugg);
                            this->ui_.textEdit->setTextCursor(cursor);
                        });
                    menu->insertAction(firstAction, action);
                }

                if (!suggestions.empty())
                {
                    menu->insertSeparator(firstAction);
                }
            }
#else
            (void)menu;
            (void)pos;
            (void)this;
#endif
        });
}

void SplitInput::mousePressEvent(QMouseEvent *event)
{
    this->giveFocus(Qt::MouseFocusReason);

    if (this->hidden)
    {
        BaseWidget::mousePressEvent(event);
    }
    // else, don't call QWidget::mousePressEvent,
    // which will call event->ignore()
}

void SplitInput::onTextChanged()
{
    this->updateCompletionPopup();
}

void SplitInput::onCursorPositionChanged()
{
    this->updateCompletionPopup();
}

void SplitInput::updateCompletionPopup()
{
    auto *channel = this->split_->getChannel().get();
    auto *tc = dynamic_cast<TwitchChannel *>(channel);
    bool showEmoteCompletion = getSettings()->emoteCompletionWithColon;
    bool showUsernameCompletion =
        tc != nullptr && getSettings()->showUsernameCompletionMenu;
    if (!showEmoteCompletion && !showUsernameCompletion)
    {
        this->hideCompletionPopup();
        return;
    }

    // check if in completion prefix
    auto &edit = *this->ui_.textEdit;
    if (edit.isCompletionInProgress())
    {
        this->hideCompletionPopup();
        return;
    }

    auto text = edit.toPlainText();
    auto position = edit.textCursor().position() - 1;

    if (text.length() == 0 || position == -1)
    {
        this->hideCompletionPopup();
        return;
    }

    for (int i = std::clamp(position, 0, (int)text.length() - 1); i >= 0; i--)
    {
        if (text[i] == ' ')
        {
            this->hideCompletionPopup();
            return;
        }

        if (text[i] == ':' && showEmoteCompletion)
        {
            if (i == 0 || text[i - 1].isSpace())
            {
                this->showCompletionPopup(text.mid(i, position - i + 1),
                                          CompletionKind::Emote);
            }
            else
            {
                this->hideCompletionPopup();
            }
            return;
        }

        if (text[i] == '@' && showUsernameCompletion)
        {
            if (i == 0 || text[i - 1].isSpace())
            {
                this->showCompletionPopup(text.mid(i, position - i + 1),
                                          CompletionKind::User);
            }
            else
            {
                this->hideCompletionPopup();
            }
            return;
        }
    }

    this->hideCompletionPopup();
}

void SplitInput::showCompletionPopup(const QString &text, CompletionKind kind)
{
    if (this->inputCompletionPopup_.isNull())
    {
        this->inputCompletionPopup_ = new InputCompletionPopup(this);
        this->inputCompletionPopup_->setInputAction(
            [that = QPointer(this)](const QString &text) mutable {
                if (auto *this2 = that.data())
                {
                    auto completions =
                        this2->inputCompletionPopup_->selectedCompletions(
                            this2->ui_.textEdit->isFirstWord());
                    this2->insertCompletionText(text);
                    this2->hideCompletionPopup();
                    if (completions)
                    {
                        auto [items, index] = *completions;
                        this2->ui_.textEdit->continueCompletion(items, index);
                    }
                }
            });
    }

    auto *popup = this->inputCompletionPopup_.data();
    assert(popup);

    popup->updateCompletion(text, kind, this->split_->getChannel());

    auto pos = this->mapToGlobal(QPoint{0, 0}) - QPoint(0, popup->height()) +
               QPoint((this->width() - popup->width()) / 2, 0);

    popup->move(pos);
    popup->show();
}

void SplitInput::hideCompletionPopup()
{
    if (auto *popup = this->inputCompletionPopup_.data())
    {
        popup->hide();
    }
}

void SplitInput::insertCompletionText(const QString &input_) const
{
    auto &edit = *this->ui_.textEdit;
    auto input = input_ + ' ';

    auto text = edit.toPlainText();
    auto position = edit.textCursor().position() - 1;

    for (int i = std::clamp(position, 0, (int)text.length() - 1); i >= 0; i--)
    {
        bool done = false;
        if (text[i] == ':')
        {
            done = true;
        }
        else if (text[i] == '@')
        {
            const auto userMention =
                formatUserMention(input_, edit.isFirstWord(),
                                  getSettings()->mentionUsersWithComma);
            input = "@" + userMention + " ";
            done = true;
        }

        if (done)
        {
            auto cursor = edit.textCursor();
            cursor.setPosition(i);
            cursor.setPosition(position + 1, QTextCursor::KeepAnchor);
            cursor.insertText(input);

            edit.setTextCursor(cursor);
            break;
        }
    }
}

bool SplitInput::hasSelection() const
{
    return this->ui_.textEdit->textCursor().hasSelection();
}

void SplitInput::clearSelection() const
{
    auto cursor = this->ui_.textEdit->textCursor();
    cursor.clearSelection();
    this->ui_.textEdit->setTextCursor(cursor);
}

bool SplitInput::isEditFirstWord() const
{
    return this->ui_.textEdit->isFirstWord();
}

QString SplitInput::getInputText() const
{
    return this->ui_.textEdit->toPlainText();
}

void SplitInput::insertText(const QString &text)
{
    this->ui_.textEdit->insertPlainText(text);
}

void SplitInput::setWhisperTarget(const QString &username) const
{
    auto cursor = this->ui_.textEdit->textCursor();
    cursor.beginEditBlock();
    cursor.movePosition(QTextCursor::Start);
    const auto input = this->getInputText();
    if (TWITCH_WHISPER_COMMANDS.contains(input.section(' ', 0, 0)))
    {
        auto prefixEnd = input.indexOf(' ');
        if (prefixEnd < 0)
        {
            prefixEnd = input.size();
        }
        while (prefixEnd < input.size() && input[prefixEnd] == ' ')
        {
            ++prefixEnd;
        }
        while (prefixEnd < input.size() && input[prefixEnd] != ' ')
        {
            ++prefixEnd;
        }
        if (prefixEnd < input.size())
        {
            ++prefixEnd;
        }
        cursor.setPosition(static_cast<int>(prefixEnd),
                           QTextCursor::KeepAnchor);
    }
    cursor.insertText("/w " + username + " ");
    cursor.endEditBlock();
    cursor.movePosition(QTextCursor::End);
    this->ui_.textEdit->setTextCursor(cursor);
}

void SplitInput::hide()
{
    if (this->isHidden())
    {
        return;
    }

    this->hidden = true;
    this->setMaximumHeight(0);
    this->updateGeometry();
}

void SplitInput::show()
{
    if (!this->isHidden())
    {
        return;
    }

    this->hidden = false;
    this->setMaximumHeight(this->scaledMaxHeight());
    this->updateGeometry();
}

bool SplitInput::isHidden() const
{
    return this->hidden;
}

bool SplitInput::isInHistorySearch() const
{
    return this->inHistorySearch;
}

void SplitInput::setInputText(const QString &newInputText)
{
    this->ui_.textEdit->setPlainText(newInputText);
}

void SplitInput::editTextChanged()
{
    auto *app = getApp();

    // set textLengthLabel value
    QString text = this->ui_.textEdit->toPlainText();

    if (this->shouldPreventInput(text))
    {
        this->ui_.textEdit->setPlainText(
            codepointSlice(text, 0, TWITCH_MESSAGE_LIMIT).toString());
        this->ui_.textEdit->moveCursor(QTextCursor::EndOfBlock);
        return;
    }

    if (text.startsWith("/r ", Qt::CaseInsensitive) &&
        this->split_->getChannel()->isTwitchChannel())
    {
        auto lastUser = app->getTwitch()->getLastUserThatWhisperedMe();
        if (!lastUser.isEmpty())
        {
            this->ui_.textEdit->setPlainText("/w " + lastUser + text.mid(2));
            this->ui_.textEdit->moveCursor(QTextCursor::EndOfBlock);
        }
    }
    else
    {
        this->textChanged.invoke(text);

        text = text.trimmed();
        text = app->getCommands()->execCommand(text, this->split_->getChannel(),
                                               true);
    }

    const auto textLength = codepointLength(text);

    QList<QTextEdit::ExtraSelection> selections;
    if (this->enableInlineReplying_ && this->replyTarget_ != nullptr)
    {
        const auto prefix = "@" + this->replyTarget_->displayName;
        const auto input = this->ui_.textEdit->toPlainText();
        if (input == prefix || input.startsWith(prefix + ' '))
        {
            QTextCursor cursor(this->ui_.textEdit->document());
            cursor.setPosition(
                static_cast<int>(qMin(input.size(), prefix.size() + 1)),
                QTextCursor::KeepAnchor);
            QTextCharFormat format;
            format.setForeground(
                this->theme->messages.textColors.chatPlaceholder);
            selections.append({.cursor = cursor, .format = format});
        }
    }
    if (textLength > 0 &&
        getSettings()->messageOverflow.getValue() == MessageOverflow::Highlight)
    {
        QTextCursor cursor = this->ui_.textEdit->textCursor();
        QTextCharFormat format;

        const auto limitPosition = static_cast<int>(
            textLength > TWITCH_MESSAGE_LIMIT
                ? codepointSlice(text, 0, TWITCH_MESSAGE_LIMIT).size()
                : text.length());

        cursor.setPosition(limitPosition, QTextCursor::MoveAnchor);
        cursor.movePosition(QTextCursor::Start, QTextCursor::KeepAnchor);
        selections.append({cursor, format});

        if (textLength > TWITCH_MESSAGE_LIMIT)
        {
            cursor.setPosition(limitPosition, QTextCursor::MoveAnchor);
            cursor.movePosition(QTextCursor::End, QTextCursor::KeepAnchor);
            format.setForeground(Qt::red);
            selections.append({cursor, format});
        }
    }

    if (!text.isEmpty() && this->inHistorySearch &&
        !this->historySearchFailed && !this->historySearchQuery.isEmpty())
    {
        auto matchIdx =
            text.indexOf(this->historySearchQuery, 0, Qt::CaseInsensitive);
        if (matchIdx >= 0)
        {
            QTextCursor cursor = this->ui_.textEdit->textCursor();
            QTextCharFormat format;
            format.setBackground(
                getTheme()->splits.input.searchHighlightBackground);
            format.setUnderlineStyle(QTextCharFormat::SingleUnderline);

            cursor.setPosition(static_cast<int>(matchIdx),
                               QTextCursor::MoveAnchor);
            cursor.setPosition(
                static_cast<int>(matchIdx + this->historySearchQuery.size()),
                QTextCursor::KeepAnchor);
            selections.append({.cursor = cursor, .format = format});
        }
    }

    // block reemit of QTextEdit::textChanged()
    {
        const QSignalBlocker b(this->ui_.textEdit);
        this->ui_.textEdit->setExtraSelections(selections);
    }

    QString labelText;

    if (textLength > 0 && getSettings()->showMessageLength)
    {
        labelText = QString::number(textLength);
        if (textLength > TWITCH_MESSAGE_LIMIT)
        {
            this->ui_.textEditLength->setStyleSheet("color: red");
        }
        else
        {
            this->ui_.textEditLength->setStyleSheet("");
        }
    }
    else
    {
        labelText = "";
    }

    this->ui_.textEditLength->setText(labelText);

    bool hasReply = false;
    if (this->enableInlineReplying_)
    {
        if (this->replyTarget_ != nullptr)
        {
            // Check if the input still starts with @username. If not, don't reply.
            //
            // We need to verify that
            // 1. the @username prefix exists and
            // 2. if a character exists after the @username, it is a space
            QString replyPrefix = "@" + this->replyTarget_->displayName;
            if (!text.startsWith(replyPrefix) ||
                (text.length() > replyPrefix.length() &&
                 text.at(replyPrefix.length()) != ' '))
            {
                this->clearReplyTarget();
            }
        }

        // Show/hide reply label if inline replies are possible
        hasReply = this->replyTarget_ != nullptr;
    }

    this->ui_.replyWrapper->setVisible(hasReply);
    this->ui_.replyLabel->setVisible(hasReply);
    this->ui_.cancelReplyButton->setVisible(hasReply);
}

void SplitInput::paintEvent(QPaintEvent * /*event*/)
{
    QPainter painter(this);

    const auto borderColor =
        this->theme->isLightTheme() ? QColor(0xcccccc) : QColor(0x333333);

    const auto drawBorder = [&painter, &borderColor](QRect rect) {
        if (rect.isEmpty())
        {
            return;
        }

        painter.fillRect(rect.left(), rect.top(), rect.width(), 1, borderColor);
        painter.fillRect(rect.left(), rect.bottom(), rect.width(), 1,
                         borderColor);
        painter.fillRect(rect.left(), rect.top(), 1, rect.height(),
                         borderColor);
        painter.fillRect(rect.right(), rect.top(), 1, rect.height(),
                         borderColor);
    };

    const auto inputBoxRect = this->ui_.inputWrapper->geometry();
    painter.fillRect(inputBoxRect, this->backgroundColor());
    drawBorder(inputBoxRect);

    if (this->enableInlineReplying_ && this->replyTarget_ != nullptr)
    {
        const auto replyRect = this->ui_.replyWrapper->geometry();
        painter.fillRect(replyRect, this->theme->splits.input.background);
        drawBorder(replyRect);

        painter.setPen(borderColor);
        QPoint replyLabelBorderStart(
            replyRect.x(),
            replyRect.y() + this->ui_.replyHbox->geometry().height());
        QPoint replyLabelBorderEnd(replyRect.right() - 1,
                                   replyLabelBorderStart.y());
        painter.drawLine(replyLabelBorderStart, replyLabelBorderEnd);
    }
}

void SplitInput::resizeEvent(QResizeEvent *event)
{
    (void)event;

    if (this->height() == this->maximumHeight())
    {
        this->ui_.textEdit->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    }
    else
    {
        this->ui_.textEdit->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    }

    this->ui_.replyMessage->setWidth(this->replyMessageWidth());
}

void SplitInput::giveFocus(Qt::FocusReason reason)
{
    this->ui_.textEdit->setFocus(reason);
}

void SplitInput::setReply(MessagePtr target)
{
    auto oldParent = this->replyTarget_;
    if (this->enableInlineReplying_ && oldParent)
    {
        // Remove old reply prefix
        auto replyPrefix = "@" + oldParent->displayName;
        auto plainText = this->ui_.textEdit->toPlainText().trimmed();
        if (plainText.startsWith(replyPrefix))
        {
            plainText.remove(0, replyPrefix.length());
        }
        this->ui_.textEdit->setPlainText(plainText.trimmed());
        this->ui_.textEdit->moveCursor(QTextCursor::EndOfBlock);
        this->ui_.textEdit->resetCompletion();
    }

    if (target != nullptr)
    {
        this->replyTarget_ = std::move(target);

        if (this->enableInlineReplying_)
        {
            this->ui_.replyMessage->setWidth(this->replyMessageWidth());
            this->ui_.replyMessage->setMessage(this->replyTarget_);

            // add spacing between reply box and input box
            this->ui_.vbox->setSpacing(this->marginForTheme());
            if (!this->isHidden())
            {
                // update maximum height to give space for message
                this->setMaximumHeight(this->scaledMaxHeight());
            }

            // Only enable reply label if inline replying
            auto replyPrefix = "@" + this->replyTarget_->displayName;
            this->ui_.textEdit->setIgnoredCompletionPrefix(replyPrefix + ' ');
            auto plainText = this->ui_.textEdit->toPlainText().trimmed();

            // This makes it so if plainText contains "@StreamerFan" and
            // we are replying to "@Streamer" we don't just leave "Fan"
            // in the text box
            if (plainText.startsWith(replyPrefix))
            {
                if (plainText.length() > replyPrefix.length())
                {
                    if (plainText.at(replyPrefix.length()) == ',' ||
                        plainText.at(replyPrefix.length()) == ' ')
                    {
                        plainText.remove(0, replyPrefix.length() + 1);
                    }
                }
                else
                {
                    plainText.remove(0, replyPrefix.length());
                }
            }
            if (!plainText.isEmpty() && !plainText.startsWith(' '))
            {
                replyPrefix.append(' ');
            }
            this->ui_.textEdit->setPlainText(replyPrefix + plainText + " ");
            this->ui_.textEdit->moveCursor(QTextCursor::EndOfBlock);
            this->ui_.textEdit->resetCompletion();
            this->ui_.replyLabel->setText("Replying to @" +
                                          this->replyTarget_->displayName);
        }
    }
    else
    {
        this->replyTarget_.reset();

        if (this->enableInlineReplying_)
        {
            this->clearReplyTarget();
        }
    }
}

void SplitInput::setPlaceholderText(const QString &text)
{
    this->ui_.textEdit->setPlaceholderText(text);
}

void SplitInput::clearInput()
{
    this->currMsg_ = "";
    this->stopHistorySearchIfNecessary();
    this->ui_.textEdit->setText("");
    this->ui_.textEdit->moveCursor(QTextCursor::Start);
    if (this->enableInlineReplying_)
    {
        this->clearReplyTarget();
    }
}

void SplitInput::clearReplyTarget()
{
    this->ui_.textEdit->setIgnoredCompletionPrefix({});
    this->replyTarget_.reset();
    this->channelView_->clearReplyNavigationTarget();
    this->ui_.replyMessage->clearMessage();
    this->ui_.vbox->setSpacing(0);
    if (!this->isHidden())
    {
        this->setMaximumHeight(this->scaledMaxHeight());
    }
}

bool SplitInput::shouldPreventInput(const QString &text) const
{
    if (getSettings()->messageOverflow.getValue() != MessageOverflow::Prevent)
    {
        return false;
    }

    auto channel = this->split_->getChannel();

    if (channel == nullptr)
    {
        return false;
    }

    if (!channel->isTwitchChannel())
    {
        // Don't respect this setting for IRC channels as the limits might be server-specific
        return false;
    }

    return codepointLength(text) > TWITCH_MESSAGE_LIMIT;
}

int SplitInput::marginForTheme() const
{
    if (this->theme->isLightTheme())
    {
        return int(3 * this->scale());
    }
    else
    {
        return int(1 * this->scale());
    }
}

void SplitInput::applyOuterMargin()
{
    auto margin = std::max(this->marginForTheme() - 1, 0);
    this->ui_.vbox->setContentsMargins(margin, margin, margin, margin);
}

int SplitInput::replyMessageWidth() const
{
    return this->ui_.inputWrapper->width() - 1 - 10;
}

void SplitInput::updateTextEditPalette()
{
    QPalette p;

    // Placeholder text color
    p.setColor(QPalette::PlaceholderText,
               this->theme->messages.textColors.chatPlaceholder);

    // Text color
    p.setColor(QPalette::Text, this->theme->messages.textColors.regular);

    // Selection background color
    p.setBrush(QPalette::Highlight,
               this->theme->isLightTheme()
                   ? QColor(u"#68B1FF"_s)
                   : this->theme->tabs.selected.backgrounds.regular);

    // Background color
    p.setBrush(QPalette::Base, this->backgroundColor());

    this->ui_.textEdit->setPalette(p);
}

QColor SplitInput::backgroundColor() const
{
    return this->backgroundColor_;
}

void SplitInput::setBackgroundColor(QColor newColor)
{
    this->backgroundColor_ = newColor;

    this->updateTextEditPalette();
    this->update();
}

std::optional<bool> SplitInput::checkSpellingOverride() const
{
    return this->checkSpellingOverride_;
}

void SplitInput::setCheckSpellingOverride(std::optional<bool> override)
{
    this->checkSpellingOverride_ = override;
    this->checkSpellingChanged();
}

bool SplitInput::shouldCheckSpelling() const
{
    if (this->checkSpellingOverride_)
    {
        return *this->checkSpellingOverride_;
    }
    return getSettings()->enableSpellChecking;
}

void SplitInput::checkSpellingChanged()
{
    QTextDocument *target = nullptr;
    if (this->shouldCheckSpelling())
    {
        target = this->ui_.textEdit->document();
    }

    if (this->inputHighlighter->document() != target)
    {
        this->inputHighlighter->setDocument(target);
    }
}

void SplitInput::updateFonts()
{
    auto *app = getApp();
    this->ui_.textEdit->setFont(
        app->getFonts()->getFont(FontStyle::ChatMedium, this->scale()));

    // NOTE: We're using TimestampMedium here to get a font that uses the tnum font feature,
    // meaning numbers get equal width & don't bounce around while the user is typing.
    auto tsMedium =
        app->getFonts()->getFont(FontStyle::TimestampMedium, this->scale());
    this->ui_.textEditLength->setFont(tsMedium);
    this->ui_.sendWaitStatus->setFont(tsMedium);
    this->ui_.replyLabel->setFont(
        app->getFonts()->getFont(FontStyle::ChatMediumBold, this->scale()));

    this->ui_.historySearchWrap->setFont(getApp()->getFonts()->getFont(
        FontStyle::ChatMediumSmall, this->scale()));
}

void SplitInput::stopHistorySearchIfNecessary()
{
    if (!this->inHistorySearch || isAppAboutToQuit())
    {
        return;
    }
    this->inHistorySearch = false;
    this->historySearchStateChanged.invoke();
    this->ui_.historySearchWrap->hide();
    this->split_->setFocusProxy(this->ui_.textEdit);
    this->ui_.textEdit->setFocus();
    this->ui_.textEdit->moveCursor(QTextCursor::End);
    this->editTextChanged();
}

void SplitInput::startHistorySearch(bool backwards, bool loop)
{
    this->lastHistorySearchBackwards = backwards;
    this->lastHistorySearchLoop = loop;
    if (this->inHistorySearch)
    {
        this->cycleHistorySearch(backwards, loop);
        return;
    }
    this->ui_.historySearchInput->clear();
    this->ui_.historySearchWrap->setVisible(true);
    this->split_->setFocusProxy(this->ui_.historySearchInput);
    this->ui_.historySearchInput->setFocus(Qt::MouseFocusReason);
    this->historySearchQuery = {};
    this->inHistorySearch = true;
    this->historySearchStateChanged.invoke();
    this->prevIndexBeforeSearch = this->prevIndex_;
    this->refreshHistorySearch(backwards, loop);
}

void SplitInput::refreshHistorySearch(bool backwards, bool loop)
{
    if (!this->inHistorySearch)
    {
        return;
    }
    this->historySearchResults.clear();
    if (this->historySearchQuery.isEmpty())
    {
        this->ui_.historySearchLabel->clear();
        this->editTextChanged();
        return;
    }
    // `prevIndex_` might've changed because the user cycled through the results.
    // However, the initial position should be used as the anchor.
    this->prevIndex_ = this->prevIndexBeforeSearch;

    qsizetype closestMatch = -1;  // initial result
    for (qsizetype i = 0; i < this->prevMsg_.size(); i++)
    {
        auto message = this->prevMsg_.at(i);
        auto matchIdx =
            message.indexOf(this->historySearchQuery, 0, Qt::CaseInsensitive);
        if (matchIdx >= 0)
        {
            this->historySearchResults.emplace_back(
                HistorySearchResult{.messageIdx = i, .message = message});
        }

        if (i == this->prevIndex_)
        {
            closestMatch =
                static_cast<qsizetype>(this->historySearchResults.size()) - 1;
        }
    }
    if (this->prevIndex_ >= this->prevMsg_.size())
    {
        closestMatch =
            static_cast<qsizetype>(this->historySearchResults.size()) - 1;
    }

    // `closestMatch` points at the last message that's before or at `prevIndex_`.
    // For forwards search, we want it to be the first message not before `prevIndex_`.
    if (!backwards && closestMatch >= 0 &&
        static_cast<size_t>(closestMatch) < this->historySearchResults.size() &&
        this->historySearchResults[closestMatch].messageIdx != this->prevIndex_)
    {
        closestMatch++;
    }

    this->historySearchResultIndex = closestMatch;

    if (loop)
    {
        this->loopHistorySearchIfNeeded(backwards);
    }

    this->updateSelectedHistorySearchMatch();
}

void SplitInput::cycleHistorySearch(bool backwards, bool loop)
{
    if (backwards)
    {
        this->historySearchResultIndex--;
    }
    else
    {
        this->historySearchResultIndex++;
    }

    if (loop)
    {
        this->loopHistorySearchIfNeeded(backwards);
    }

    this->historySearchResultIndex =
        std::clamp(this->historySearchResultIndex, -1LL,
                   static_cast<qsizetype>(this->historySearchResults.size()));

    this->updateSelectedHistorySearchMatch();
}

void SplitInput::loopHistorySearchIfNeeded(bool backwards)
{
    if (backwards && this->historySearchResultIndex < 0)
    {
        this->historySearchResultIndex =
            static_cast<qsizetype>(this->historySearchResults.size()) - 1;
    }
    else if (!backwards &&
             std::cmp_greater_equal(this->historySearchResultIndex,
                                    this->historySearchResults.size()))
    {
        this->historySearchResultIndex = 0;
    }
}

void SplitInput::updateSelectedHistorySearchMatch()
{
    if (this->historySearchResultIndex < 0 ||
        std::cmp_greater_equal(this->historySearchResultIndex,
                               this->historySearchResults.size()))
    {
        this->updateHistorySearchStatus(true, "no match");
        return;
    }

    const auto &current = this->historySearchResults[static_cast<size_t>(
        this->historySearchResultIndex)];

    this->prevIndex_ = static_cast<int>(current.messageIdx);
    this->ui_.textEdit->setPlainText(current.message);

    this->updateHistorySearchStatus(
        false, QString::number(this->historySearchResults.size() -
                               this->historySearchResultIndex) %
                   '/' % QString::number(this->historySearchResults.size()));

    this->editTextChanged();
}

void SplitInput::updateHistorySearchStatus(bool failed, const QString &message)
{
    if (failed && !this->historySearchFailed)
    {
        QPalette palette = this->ui_.historySearchWrap->palette();
        auto failColor = getTheme()->splits.input.searchFailText;
        palette.setColor(QPalette::Text, failColor);
        palette.setColor(QPalette::WindowText, failColor);
        this->ui_.historySearchWrap->setPalette(palette);
    }
    else if (!failed && this->historySearchFailed)
    {
        QPalette palette = this->ui_.historySearchWrap->palette();
        palette.setColor(QPalette::Text, getTheme()->splits.input.text);
        palette.setColor(QPalette::WindowText, getTheme()->splits.input.text);
        this->ui_.historySearchWrap->setPalette(palette);
    }
    this->historySearchFailed = failed;

    this->ui_.historySearchLabel->setText(message);
}

void SplitInput::setSendWaitStatus(const QString &text) const
{
    this->ui_.sendWaitStatus->setText(text);
    if (text.isEmpty())
    {
        this->ui_.sendWaitStatus->setHidden(true);
    }
    else
    {
        this->ui_.sendWaitStatus->setHidden(!getSettings()->showSendWaitTimer);
    }
}

}  // namespace chatterino

#include "SplitInput.moc"
