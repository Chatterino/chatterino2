// SPDX-FileCopyrightText: 2024 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#include "messages/layouts/MessageLayout.hpp"

#include "Application.hpp"
#include "controllers/accounts/AccountController.hpp"
#include "controllers/messagebuttons/MessageButton.hpp"
#include "messages/layouts/MessageLayoutContext.hpp"
#include "messages/layouts/MessageLayoutElement.hpp"
#include "messages/MessageBuilder.hpp"
#include "messages/MessageElement.hpp"
#include "mocks/BaseApplication.hpp"
#include "singletons/Fonts.hpp"
#include "singletons/Settings.hpp"
#include "singletons/Theme.hpp"
#include "singletons/WindowManager.hpp"
#include "Test.hpp"

#include <QDebug>
#include <QString>

#include <memory>

using namespace chatterino;

namespace {

class MockApplication : public mock::BaseApplication
{
public:
    MockApplication()
        : windowManager(this->args_, this->paths_, this->settings, this->theme,
                        this->fonts)
    {
    }

    WindowManager *getWindows() override
    {
        return &this->windowManager;
    }

    AccountController *getAccounts() override
    {
        return &this->accounts;
    }

    AccountController accounts;
    WindowManager windowManager;
};

constexpr int WIDTH = 300;

class MessageLayoutTest
{
public:
    // "aaaaaaaa bbbbbbbb cccccccc"
    MessageLayoutTest(const QString &text)
    {
        MessageBuilder builder;
        builder.append(
            std::make_unique<TextElement>(text, MessageElementFlag::Text));
        this->layout = std::make_unique<MessageLayout>(builder.release());
        MessageColors colors;
        this->layout->layout(
            {
                .messageColors = colors,
                .flags = MessageElementFlag::Text,
                .width = WIDTH,
                .scale = 1,
                .imageScale = 1,
            },
            false);
    }

    MockApplication mockApplication;
    std::unique_ptr<MessageLayout> layout;
};

}  // namespace

TEST(TextElement, BasicCase)
{
    auto test = MessageLayoutTest("abc");

    // Simulate we are clicking on the first word
    auto point = QPoint(WIDTH / 20, test.layout->getHeight() / 2);

    const auto *hoveredElement = test.layout->getElementAt(point);
    ASSERT_NE(hoveredElement, nullptr);

    const auto [wordStart, wordEnd] =
        test.layout->getWordBounds(hoveredElement, point);

    EXPECT_EQ(wordStart, 0);
    EXPECT_EQ(wordEnd, 3);
}

namespace {

/// Lays out a message containing only a moderation element (as built for a
/// chat message) and returns the number of clickable buttons
size_t countButtons(bool authorIsModerator, bool authorIsBroadcaster,
                    MessageElementFlags flags,
                    const std::vector<MessageButton> *messageButtons)
{
    MessageBuilder builder;
    builder.emplace<TwitchModerationElement>(
        std::weak_ptr<Channel>{}, authorIsModerator, authorIsBroadcaster);
    MessageLayout layout(builder.release());
    MessageColors colors;
    layout.layout(
        {
            .messageColors = colors,
            .flags = flags,
            .width = WIDTH,
            .scale = 1,
            .imageScale = 1,
            .messageButtons = messageButtons,
        },
        false);

    size_t count = 0;
    for (int x = 0; x < WIDTH; x++)
    {
        const auto *element =
            layout.getElementAt(QPoint(x, layout.getHeight() / 2));
        if (element != nullptr && element->getLink().type == Link::UserAction)
        {
            count++;
            x = int(element->getRect().right());
        }
    }
    return count;
}

}  // namespace

TEST(TwitchModerationElement, MessageButtonsShownForEveryAuthor)
{
    MockApplication app;
    std::vector<MessageButton> buttons{
        MessageButton("Greet", "hi {user.name}"),
        MessageButton("Shoutout", "!so {user.name}"),
    };

    // mod mode off: only message buttons
    EXPECT_EQ(countButtons(false, false, {}, &buttons), 2);
    EXPECT_EQ(countButtons(true, false, {}, &buttons), 2);
    EXPECT_EQ(countButtons(false, true, {}, &buttons), 2);

    // no message buttons in this split
    EXPECT_EQ(countButtons(true, false, {}, nullptr), 0);

    // mod mode on (no moderation buttons defined in the test settings):
    // message buttons must still be shown for every author
    EXPECT_EQ(countButtons(false, false, MessageElementFlag::ModeratorTools,
                           &buttons),
              2);
    EXPECT_EQ(
        countButtons(true, false, MessageElementFlag::ModeratorTools, &buttons),
        2);
    EXPECT_EQ(
        countButtons(false, true, MessageElementFlag::ModeratorTools, &buttons),
        2);
}
