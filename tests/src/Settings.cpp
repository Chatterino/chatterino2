// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#include "singletons/Settings.hpp"

#include "common/Env.hpp"
#include "controllers/accounts/AccountController.hpp"
#include "controllers/highlights/types/AnyHighlight.hpp"
#include "lib/Snapshot.hpp"
#include "messages/Emote.hpp"
#include "messages/Message.hpp"
#include "mocks/EmptyApplication.hpp"
#include "providers/twitch/TwitchBadges.hpp"
#include "Test.hpp"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QString>

using namespace chatterino;
using namespace Qt::StringLiterals;

namespace {

/// Controls whether snapshots will be updated (true) or verified (false)
///
/// In CI, all snapshots must be verified, thus the integrity tests checks for
/// this constant.
///
/// When adding a test, start with `{ "input": "..." }` and set this to `true`
/// to generate an initial snapshot. Make sure to verify the output!
const bool UPDATE_SNAPSHOTS =
    chatterino::env::readBool("CHATTERINO_UPDATE_TEST_SNAPSHOTS", false);

class MigrationApplication : public mock::EmptyApplication
{
public:
    MigrationApplication(const QString &settingsData)
        : mock::EmptyApplication(settingsData)
        , settings(this->modes_, this->args_, this->settingsDir.path(),
                   {
                       .isTest = true,
                       .runMigrations = true,
                       .runCleanup = false,
                   })
        , updates(this->modes_, this->paths_, this->settings)
    {
    }

    Updates &getUpdates() override
    {
        return this->updates;
    }

    Settings settings;
    Updates updates;
};

class CleanupApplication : public mock::EmptyApplication
{
public:
    CleanupApplication(const QString &settingsData, bool runMigrations)
        : mock::EmptyApplication(settingsData)
        , settings(this->modes_, this->args_, this->settingsDir.path(),
                   {
                       .isTest = true,
                       .runMigrations = runMigrations,
                       .runCleanup = true,
                   })
        , updates(this->modes_, this->paths_, this->settings)
    {
    }

    Updates &getUpdates() override
    {
        return this->updates;
    }

    Settings settings;
    Updates updates;
};

}  // namespace

class TestSettingsMigration : public ::testing::TestWithParam<QString>
{
public:
    static const QString TEST_CATEGORY;

    void SetUp() override
    {
        auto param = TestSettingsMigration::GetParam();
        this->snapshot = testlib::Snapshot::read(TEST_CATEGORY, param);
    }

    void TearDown() override
    {
        this->snapshot.reset();
    }

    std::unique_ptr<testlib::Snapshot> snapshot;
};

const QString TestSettingsMigration::TEST_CATEGORY = u"Settings/migration"_s;

class TestSettingsCleanup : public ::testing::TestWithParam<QString>
{
public:
    static const QString TEST_CATEGORY;

    void SetUp() override
    {
        auto param = TestSettingsCleanup::GetParam();
        this->snapshot = testlib::Snapshot::read(TEST_CATEGORY, param);
    }

    void TearDown() override
    {
        this->snapshot.reset();
    }

    std::unique_ptr<testlib::Snapshot> snapshot;
};

const QString TestSettingsCleanup::TEST_CATEGORY = u"Settings/cleanup"_s;

TEST_P(TestSettingsMigration, Run)
{
    QJsonObject got;

    MigrationApplication app(
        QJsonDocument(this->snapshot->input().toObject()).toJson());

    QFile settingsFile(app.settingsDir.filePath("settings.json"));
    ASSERT_TRUE(settingsFile.open(QFile::ReadOnly))
        << "failed to open" << app.settingsDir.filePath("settings.json");
    auto content = settingsFile.readAll();
    settingsFile.close();

    got = QJsonDocument::fromJson(content).object();

    if (!snapshot->run(got, UPDATE_SNAPSHOTS))
    {
        // The snapshot failed - using EXPECT_EQ here to try to get some better output
        EXPECT_EQ(QJsonDocument(snapshot->output().toObject()).toJson(),
                  QJsonDocument(got).toJson())
            << "Snapshot " << snapshot->name() << " comparison";
        FAIL() << "Snapshot " << snapshot->name() << " failed";
    }
}

INSTANTIATE_TEST_SUITE_P(SettingsMigration, TestSettingsMigration,
                         testing::ValuesIn(testlib::Snapshot::discover(
                             TestSettingsMigration::TEST_CATEGORY)));

TEST(SettingsMigration, Integrity)
{
    ASSERT_FALSE(UPDATE_SNAPSHOTS);  // make sure fixtures are actually tested
}

TEST_P(TestSettingsCleanup, Run)
{
    QJsonObject got;

    auto runMigrations = this->snapshot->param("runMigrations").toBool(true);

    CleanupApplication app(
        QJsonDocument(this->snapshot->input().toObject()).toJson(),
        runMigrations);

    QFile settingsFile(app.settingsDir.filePath("settings.json"));
    ASSERT_TRUE(settingsFile.open(QFile::ReadOnly))
        << "failed to open" << app.settingsDir.filePath("settings.json");
    auto content = settingsFile.readAll();
    settingsFile.close();

    got = QJsonDocument::fromJson(content).object();

    if (!snapshot->run(got, UPDATE_SNAPSHOTS))
    {
        // The snapshot failed - using EXPECT_EQ here to try to get some better output
        EXPECT_EQ(QJsonDocument(snapshot->output().toObject()).toJson(),
                  QJsonDocument(got).toJson())
            << "Snapshot " << snapshot->name() << " comparison";
        FAIL() << "Snapshot " << snapshot->name() << " failed";
    }
}

INSTANTIATE_TEST_SUITE_P(SettingsCleanup, TestSettingsCleanup,
                         testing::ValuesIn(testlib::Snapshot::discover(
                             TestSettingsCleanup::TEST_CATEGORY)));

TEST(SettingsCleanup, Integrity)
{
    ASSERT_FALSE(UPDATE_SNAPSHOTS);  // make sure fixtures are actually tested
}

TEST(Settings, DefaultHighlightSerialization)
{
    using namespace chatterino::highlights;

    rapidjson::Document d;
    auto &a = d.GetAllocator();

    {
        // A default-initialized variant will contain the first variant type
        AnyHighlight highlight;
        auto v = pajlada::Serialize<AnyHighlight>::get(highlight, a);
        ASSERT_EQ(R"({"id":"invalid"})", rj::stringify(v));
    }

    {
        // A highlight with an invalid ID will be initialized as an invalid highlight
        rapidjson::Document d;
        d.Parse(R"({"id":"nonexistanthighlight"})");

        bool error = false;

        AnyHighlight highlight;
        auto v = pajlada::Deserialize<AnyHighlight>::get(d, &error);

        ASSERT_TRUE(error);
        ASSERT_EQ(v.index(), 0);
        ASSERT_TRUE((std::is_same_v<std::variant_alternative_t<0, AnyHighlight>,
                                    InvalidHighlight>));

        auto rjv = pajlada::Serialize<AnyHighlight>::get(v, a);
        ASSERT_EQ(R"({"id":"invalid"})", rj::stringify(rjv));
    }

    {
        // Should be the same as a default-initialized variant
        AnyHighlight highlight = YourUsernameHighlight();
        auto v = pajlada::Serialize<AnyHighlight>::get(highlight, a);
        ASSERT_EQ(R"({"id":"yourusername"})", rj::stringify(v));
    }

    {
        AnyHighlight highlight = AutomodCaughtHighlight();
        auto v = pajlada::Serialize<AnyHighlight>::get(highlight, a);
        ASSERT_EQ(R"({"id":"automodcaught"})", rj::stringify(v));
    }

    {
        AnyHighlight highlight = MessageHighlight(u"test");
        auto v = pajlada::Serialize<AnyHighlight>::get(highlight, a);
        ASSERT_EQ(R"({"id":"test","type":"message"})", rj::stringify(v));

        bool error = false;
        AnyHighlight out = pajlada::Deserialize<AnyHighlight>::get(v, &error);
        ASSERT_FALSE(error);
        ASSERT_EQ(highlight.index(), out.index());
    }
}

TEST(Settings, MessageHighlight)
{
    static constexpr QStringView id{u"id"};
    using namespace chatterino::highlights;

    auto t = [](const AnyHighlight &h1, const AnyHighlight &h2) {
        // clang-format off
        //
        ASSERT_EQ(getID(h1), getID(h2))  << "The ID of the highlights must match, got '" << getID(h1) << "' and '" << getID(h2) << "'";

        ASSERT_EQ(getDefaultName(h1), getDefaultName(h2))  << "The default name of the highlights must match, got '" << getDefaultName(h1) << "' and '" << getDefaultName(h2) << "'";

        ASSERT_EQ(getHighlightTypeName(h1), getHighlightTypeName(h2))  << "The type name of the highlights must match, got '" << getHighlightTypeName(h1) << "' and '" << getHighlightTypeName(h2) << "'";

        ASSERT_EQ(getName(h1), getName(h2))  << "getName must match, got '" << getName(h1) << "' and '" << getName(h2) << "'";

        ASSERT_EQ(hasUserDefinedName(h1), hasUserDefinedName(h2))  << "hasUserDefinedName must match, got '" << hasUserDefinedName(h1) << "' and '" << hasUserDefinedName(h2) << "'";

        ASSERT_EQ(isEnabled(h1), isEnabled(h2))  << "isEnabled must match, got '" << isEnabled(h1) << "' and '" << isEnabled(h2) << "'";

        ASSERT_EQ(getSound(h1), getSound(h2))  << "getSound must match, got '" << getSound(h1) << "' and '" << getSound(h2) << "'";

        ASSERT_EQ(getDefaultSound(h1), getDefaultSound(h2))  << "getDefaultSound must match, got '" << getDefaultSound(h1) << "' and '" << getDefaultSound(h2) << "'";

        ASSERT_EQ(shouldShowInMentions(h1), shouldShowInMentions(h2))  << "shouldShowInMentions must match, got '" << shouldShowInMentions(h1) << "' and '" << shouldShowInMentions(h2) << "'";

        ASSERT_EQ(shouldAlert(h1), shouldAlert(h2))  << "shouldAlert must match, got '" << shouldAlert(h1) << "' and '" << shouldAlert(h2) << "'";

        ASSERT_EQ(shouldPlaySound(h1), shouldPlaySound(h2))  << "shouldPlaySound must match, got '" << shouldPlaySound(h1) << "' and '" << shouldPlaySound(h2) << "'";

        const auto *m1 = std::get_if<MessageHighlight>(&h1);
        const auto *m2 = std::get_if<MessageHighlight>(&h2);

        ASSERT_NE(m1, nullptr) << "h1 must be a MessageHighlight";
        ASSERT_NE(m2, nullptr) << "h2 must be a MessageHighlight";

        ASSERT_EQ(m1->isRegex(), m2->isRegex()) << "isRegex must match, got '" << m1->isRegex() << "' and '" << m2->isRegex() << "'";

        ASSERT_EQ(m1->isCaseSensitive(), m2->isCaseSensitive()) << "isCaseSensitive must match, got '" << m1->isCaseSensitive() << "' and '" << m2->isCaseSensitive() << "'";

        // clang-format on
    };

    rapidjson::Document d;
    auto &a = d.GetAllocator();

    {
        MessageHighlight h1{id};
        auto v = pajlada::Serialize<AnyHighlight>::get(h1, a);
        ASSERT_EQ(R"({"id":"id","type":"message"})", rj::stringify(v));
        auto h2 = pajlada::Deserialize<AnyHighlight>::get(v);
        auto *h3 = std::get_if<MessageHighlight>(&h2);
        ASSERT_EQ(h1.isRegex(), false);
        ASSERT_EQ(h1.isCaseSensitive(), false);
        ASSERT_NE(h3, nullptr);
        t(h1, h2);
        t(h1, *h3);
    }

    {
        MessageHighlight h1{id};
        h1.setRegex(true);
        auto v = pajlada::Serialize<AnyHighlight>::get(h1, a);
        // clang-format off
        ASSERT_EQ(R"({"id":"id","type":"message","regex":true})", rj::stringify(v));
        // clang-format on
        auto h2 = pajlada::Deserialize<AnyHighlight>::get(v);
        auto *h3 = std::get_if<MessageHighlight>(&h2);
        ASSERT_EQ(h1.isRegex(), true);
        ASSERT_EQ(h1.isCaseSensitive(), false);
        ASSERT_NE(h3, nullptr);
        t(h1, h2);
        t(h1, *h3);
    }

    {
        MessageHighlight h1{id};
        h1.setRegex(false);
        auto v = pajlada::Serialize<AnyHighlight>::get(h1, a);
        // clang-format off
        ASSERT_EQ(R"({"id":"id","type":"message","regex":false})", rj::stringify(v));
        // clang-format on
        auto h2 = pajlada::Deserialize<AnyHighlight>::get(v);
        auto *h3 = std::get_if<MessageHighlight>(&h2);
        ASSERT_EQ(h1.isRegex(), false);
        ASSERT_EQ(h1.isCaseSensitive(), false);
        ASSERT_NE(h3, nullptr);
        t(h1, h2);
        t(h1, *h3);
    }

    {
        MessageHighlight h1{id};
        h1.setRegex(false);
        h1.setCaseSensitive(true);
        auto v = pajlada::Serialize<AnyHighlight>::get(h1, a);
        // clang-format off
        ASSERT_EQ(R"({"id":"id","type":"message","regex":false,"caseSensitive":true})", rj::stringify(v));
        // clang-format on
        auto h2 = pajlada::Deserialize<AnyHighlight>::get(v);
        auto *h3 = std::get_if<MessageHighlight>(&h2);
        ASSERT_EQ(h1.isRegex(), false);
        ASSERT_EQ(h1.isCaseSensitive(), true);
        ASSERT_NE(h3, nullptr);
        t(h1, h2);
        t(h1, *h3);
    }
}
