// SPDX-FileCopyrightText: 2022 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#include "controllers/userdata/UserDataController.hpp"

#include "debug/Benchmark.hpp"
#include "singletons/Paths.hpp"
#include "util/CombinePath.hpp"
#include "util/Helpers.hpp"

#include <type_traits>

namespace {

using namespace chatterino;

std::shared_ptr<pajlada::Settings::SettingManager> initSettingsInstance(
    const Paths &paths)
{
    auto sm = std::make_shared<pajlada::Settings::SettingManager>();

    auto path = combinePath(paths.settingsDirectory, "user-data.json");

    sm->setPath(path.toUtf8().toStdString());

    sm->setBackupEnabled(true);
    sm->setBackupSlots(9);

    using SaveMethod = pajlada::Settings::SettingManager::SaveMethod;
    sm->saveMethod =
        static_cast<SaveMethod>(static_cast<std::underlying_type_t<SaveMethod>>(
                                    SaveMethod::SaveOnSettingChange) |
                                static_cast<std::underlying_type_t<SaveMethod>>(
                                    SaveMethod::OnlySaveIfChanged));

    return sm;
}

}  // namespace

namespace chatterino {

UserDataController::UserDataController(const Paths &paths)
    : sm(initSettingsInstance(paths))
    , setting("/users", pajlada::Settings::SettingOption::CompareBeforeSet,
              this->sm)
{
    this->sm->load();
    this->users = this->setting.getValue();
}

std::optional<UserData> UserDataController::getUser(const QString &userID) const
{
    if (userID.isEmpty())
    {
        return std::nullopt;
    }

    std::shared_lock lock(this->usersMutex);
    auto it = this->users.find(userID);

    if (it == this->users.end())
    {
        return std::nullopt;
    }

    return it->second;
}

std::unordered_map<QString, UserData> UserDataController::getUsers() const
{
    std::shared_lock lock(this->usersMutex);
    return this->users;
}

void UserDataController::setUserColor(const QString &userID,
                                      const QString &colorString)
{
    if (userID.isEmpty())
    {
        return;
    }

    std::unique_lock lock(this->usersMutex);

    auto c = this->users;
    auto it = c.find(userID);
    std::optional<QColor> finalColor =
        makeConditionedOptional(!colorString.isEmpty(), QColor(colorString));
    if (it == c.end())
    {
        if (!finalColor)
        {
            // Early out - user is not configured and will not get a new color
            return;
        }

        UserData user;
        user.color = finalColor;
        c.insert({userID, user});
    }
    else
    {
        it->second.color = finalColor;
    }

    this->update(std::move(c), std::move(lock));
}

void UserDataController::saveSnapshot()
{
    BenchmarkGuard benchmark("UserDataController::saveSnapshot");

    auto *d = new rapidjson::Document(rapidjson::kObjectType);
    rapidjson::Document::AllocatorType &a = d->GetAllocator();

    auto storeSettingInSnapshot = [&](auto &setting) {
        rapidjson::Value key(setting.getPath().c_str(), a);
        auto settingData = setting.getData().lock();
        if (!settingData)
        {
            return;
        }
        auto *curVal = settingData->unmarshalJSON();
        if (curVal == nullptr)
        {
            return;
        }

        rapidjson::Value val;
        val.CopyFrom(*curVal, a);
        d->AddMember(key.Move(), val.Move(), a);
    };

    storeSettingInSnapshot(this->setting);

    this->snapshot_.reset(d);
}

void UserDataController::restoreSnapshot()
{
    if (!this->snapshot_)
    {
        return;
    }

    BenchmarkGuard benchmark("UserDataController::restoreSnapshot");

    const auto &snapshot = *this->snapshot_;

    if (!snapshot.IsObject())
    {
        return;
    }

    auto restoreSettingFromSnapshot = [&snapshot](auto &setting) {
        const char *path = setting.getPath().c_str();

        if (!snapshot.HasMember(path))
        {
            return;
        }

        auto settingData = setting.getData().lock();
        if (!settingData)
        {
            return;
        }

        pajlada::Settings::SignalArgs args;
        // NOTE: The settings library doesn't allow for custom sources. Preferably, we'd be able to provide something like a custom enum here and be explicit that this is from a "restore snapshot" event.
        args.source = pajlada::Settings::SignalArgs::Source::External;
        args.compareBeforeSet = true;

        settingData->marshalJSON(snapshot[path], std::move(args));
    };

    restoreSettingFromSnapshot(this->setting);
}

void UserDataController::update(
    std::unordered_map<QString, UserData> &&newUsers,
    std::unique_lock<std::shared_mutex> usersLock)
{
    // Remove empty user data items
    std::erase_if(newUsers, [](const auto &pair) {
        return pair.second.isEmpty();
    });

    this->users = std::move(newUsers);
    this->setting.setValue(this->users);

    // unlock before invoking updated signal
    usersLock.unlock();

    this->userDataUpdated_.invoke();
}

void UserDataController::setUserNotes(const QString &userID,
                                      const QString &notes)
{
    if (userID.isEmpty())
    {
        return;
    }

    std::unique_lock lock(this->usersMutex);

    auto users = this->users;
    users[userID].notes = notes;

    this->update(std::move(users), std::move(lock));
}

pajlada::Signals::NoArgSignal &UserDataController::userDataUpdated()
{
    return this->userDataUpdated_;
}

}  // namespace chatterino
