// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#include "providers/twitch/api/Helix.hpp"

#include "common/enums/UsernameDisplayMode.hpp"
#include "Test.hpp"

#include <QColor>
#include <QJsonDocument>

namespace chatterino {

TEST(HelixMinimalUser, Formatted)
{
    using UsernameDisplayMode::LocalizedName;
    using UsernameDisplayMode::Username;
    using UsernameDisplayMode::UsernameAndLocalizedName;

    // clang-format off

    HelixMinimalUser forsen{
        .id = "22484632",
        .login = "forsen",
        .displayName = "forsen",
    };
    EXPECT_EQ(forsen.formatted(Username), "forsen");
    EXPECT_EQ(forsen.formatted(LocalizedName), "forsen");
    EXPECT_EQ(forsen.formatted(UsernameAndLocalizedName), "forsen");

    HelixMinimalUser ta420{
        .id = "117166826",
        .login = "testaccount_420",
        .displayName = "테스트계정420",
    };
    EXPECT_EQ(ta420.formatted(Username), "testaccount_420");
    EXPECT_EQ(ta420.formatted(LocalizedName), "테스트계정420");
    EXPECT_EQ(ta420.formatted(UsernameAndLocalizedName), "testaccount_420 (테스트계정420)");

    HelixMinimalUser nymn{
        .id = "62300805",
        .login = "nymn",
        .displayName = "NymN",
    };
    EXPECT_EQ(nymn.formatted(Username), "NymN");
    EXPECT_EQ(nymn.formatted(LocalizedName), "NymN");
    EXPECT_EQ(nymn.formatted(UsernameAndLocalizedName), "NymN");

    // clang-format on
}

TEST(HelixPinnedChatMessage, ParsesEmoteFragments)
{
    const auto json = QJsonDocument::fromJson(
        R"({
            "sender_user_id": "1",
            "sender_user_login": "viewer",
            "sender_user_name": "Viewer",
            "pinned_by_user_id": "2",
            "pinned_by_user_login": "streamer",
            "pinned_by_user_name": "Streamer",
            "message_id": "message-id",
            "message": {
                "text": "Hi Kappa!",
                "fragments": [
                    {"type": "text", "text": "Hi ", "emote": null},
                    {
                        "type": "emote",
                        "text": "Kappa",
                        "emote": {"id": "25"}
                    },
                    {"type": "text", "text": "!", "emote": null}
                ]
            },
            "starts_at": "2024-01-01T00:00:00Z",
            "ends_at": ""
        })");
    const HelixPinnedChatMessage message{json.object()};

    ASSERT_EQ(message.fragments.size(), 3);
    EXPECT_EQ(message.fragments[0].text, "Hi ");
    EXPECT_TRUE(message.fragments[0].emoteID.isEmpty());
    EXPECT_EQ(message.fragments[1].text, "Kappa");
    EXPECT_EQ(message.fragments[1].emoteID, "25");
    EXPECT_EQ(message.fragments[2].text, "!");
    EXPECT_TRUE(message.fragments[2].emoteID.isEmpty());
}

}  // namespace chatterino
