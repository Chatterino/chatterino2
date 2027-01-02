// SPDX-FileCopyrightText: 2025 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#include "singletons/NativeMessaging.hpp"

#include "common/Literals.hpp"
#include "Test.hpp"
#include "util/CombinePath.hpp"

#include <QDir>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>
#include <QTemporaryDir>

using namespace chatterino;
using namespace chatterino::literals;

using namespace chatterino::nm::detail;

class NativeMessagingFixture : public ::testing::Test
{
    QTemporaryDir tempDir;

protected:
    NativeMessagingFixture()
        : dir(combinePath(this->tempDir.path(), QString("native-messaging")))
    {
    }

    QDir dir;
};

TEST_F(NativeMessagingFixture, writeManifestToSubDirCreated)
{
    // writeManifestTo should succeed if the subdir directory is created
    ASSERT_TRUE(this->dir.mkpath("."));

    ASSERT_TRUE(writeManifestTo(this->dir.path(), "native-messaging-hosts",
                                "test.json", QJsonDocument())
                    .has_value());

    QDir nmDir = combinePath(this->dir.path(), "native-messaging-hosts");

    ASSERT_TRUE(nmDir.exists());

    ASSERT_TRUE(QFile(combinePath(nmDir.path(), "test.json")).exists());
}

TEST_F(NativeMessagingFixture, writeManifestToSubDirNotCreated)
{
    // writeManifestTo should fail if the subdir is not created
    ASSERT_EQ(writeManifestTo(this->dir.path(), "native-messaging-hosts",
                              "test.json", QJsonDocument())
                  .error(),
              QString("Failed to create native-messaging-hosts in %1")
                  .arg(this->dir.path()));
}

TEST_F(NativeMessagingFixture, writeManifestToWindowsCurrentDir)
{
    // writeManifestTo should succeed if the subdir is created and the path to create is "."
    ASSERT_TRUE(this->dir.mkpath("."));

    ASSERT_TRUE(
        writeManifestTo(this->dir.path(), ".", "test.json", QJsonDocument())
            .has_value());

    ASSERT_TRUE(QFile(combinePath(this->dir.path(), "test.json")).exists());
}

#ifndef Q_OS_WIN
TEST(NativeMessaging, parseCustomPath)
{
    ASSERT_EQ(parseCustomPath("/my/custom/path/to/manifest.json"),
              std::optional{"/my/custom/path/to/manifest.json"});

    ASSERT_EQ(parseCustomPath(""), std::nullopt);

    ASSERT_EQ(parseCustomPath("~/path/to/manifest.json"),
              std::optional{QDir::homePath() % "/path/to/manifest.json"});

    ASSERT_EQ(parseCustomPath("relative/path/to/manifest.json"), std::nullopt);

#    ifdef Q_OS_LINUX
    ASSERT_EQ(parseCustomPath("$XDG_CONFIG_HOME/path/to/manifest.json"),
              std::optional{QStandardPaths::standardLocations(
                                QStandardPaths::GenericConfigLocation)
                                .constFirst() %
                            "/path/to/manifest.json"});

    ASSERT_EQ(parseCustomPath("$XDG_DATA_HOME/path/to/manifest.json"),
              std::optional{QStandardPaths::standardLocations(
                                QStandardPaths::GenericDataLocation)
                                .constFirst() %
                            "/path/to/manifest.json"});
#    endif
}
#endif

namespace {

QJsonObject parseJson(const char *json)
{
    return QJsonDocument::fromJson(json).object();
}

}  // namespace

TEST(NativeMessaging, parseWindowId)
{
    ASSERT_EQ(parseWindowId(QJsonValue(u"1234"_s)), 1234ULL);
    ASSERT_EQ(parseWindowId(QJsonValue(1234)), 1234ULL);
    ASSERT_EQ(parseWindowId(QJsonValue(u"18446744073709551615"_s)),
              18446744073709551615ULL);

    ASSERT_EQ(parseWindowId(QJsonValue()), std::nullopt);
    ASSERT_EQ(parseWindowId(QJsonValue(u""_s)), std::nullopt);
    ASSERT_EQ(parseWindowId(QJsonValue(u"0"_s)), std::nullopt);
    ASSERT_EQ(parseWindowId(QJsonValue(u"12ab"_s)), std::nullopt);
    ASSERT_EQ(parseWindowId(QJsonValue(-1)), std::nullopt);
    ASSERT_EQ(parseWindowId(QJsonValue(1.5)), std::nullopt);
    ASSERT_EQ(parseWindowId(QJsonValue(true)), std::nullopt);
}

TEST(NativeMessaging, parsePopupRequest)
{
    ASSERT_EQ(
        parsePopupRequest(parseJson(R"({"type": "twitch", "name": "forsen"})")),
        std::optional(PopupRequest{
            .channelName = u"forsen"_s,
            .parentWindowId = std::nullopt,
            .bounds = std::nullopt,
        }));

    ASSERT_EQ(parsePopupRequest(parseJson(R"({
        "type": "twitch",
        "name": "forsen",
        "parentWindowId": "1234",
        "bounds": {"x": 10, "y": 20, "width": 300, "height": 400}
    })")),
              std::optional(PopupRequest{
                  .channelName = u"forsen"_s,
                  .parentWindowId = 1234ULL,
                  .bounds = QRect(10, 20, 300, 400),
              }));

    // no channel, or not a Twitch channel
    ASSERT_EQ(parsePopupRequest(parseJson(R"({"type": "twitch"})")),
              std::nullopt);
    ASSERT_EQ(parsePopupRequest(parseJson(R"({"type": "twitch", "name": ""})")),
              std::nullopt);
    ASSERT_EQ(parsePopupRequest(parseJson(R"({"name": "forsen"})")),
              std::nullopt);

    // the name is sent in raw IRC commands
    ASSERT_EQ(parsePopupRequest(parseJson(
                  R"({"type": "twitch", "name": "a\r\nPRIVMSG #b :c"})")),
              std::nullopt);
    ASSERT_EQ(parsePopupRequest(
                  parseJson(R"({"type": "twitch", "name": "forsen\n"})")),
              std::nullopt);
    ASSERT_EQ(parsePopupRequest(
                  parseJson(R"({"type": "twitch", "name": "for sen"})")),
              std::nullopt);
    ASSERT_EQ(
        parsePopupRequest(parseJson(
            R"({"type": "twitch", "name": "aaaaaaaaaaaaaaaaaaaaaaaaaa"})")),
        std::nullopt);

    // a parent or bounds that are given must be valid
    ASSERT_EQ(
        parsePopupRequest(parseJson(
            R"({"type": "twitch", "name": "forsen", "parentWindowId": "x"})")),
        std::nullopt);
    ASSERT_EQ(parsePopupRequest(parseJson(R"({
        "type": "twitch",
        "name": "forsen",
        "parentWindowId": 1234,
        "bounds": {"x": 0, "y": 0, "width": 0, "height": 400}
    })")),
              std::nullopt);
}
