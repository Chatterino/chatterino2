// SPDX-FileCopyrightText: 2016 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#pragma once

#include "widgets/BaseWindow.hpp"

#include <pajlada/settings/setting.hpp>
#include <pajlada/signals/signal.hpp>
#include <pajlada/signals/signalholder.hpp>

namespace chatterino {

class LabelButton;
class Theme;
class UpdateDialog;
class SplitNotebook;
class Channel;
class SvgButton;

/**
 * @exposeenum c2.WindowType
 */
enum class WindowType { Main, Popup, Attached };

#if defined(Q_OS_LINUX) || defined(Q_OS_WIN)
#    define CHATTERINO_SUPPORTS_WINDOW_TRANSPARENCY
#endif

class Window : public BaseWindow
{
    Q_OBJECT

public:
    explicit Window(WindowType type, QWidget *parent);

    WindowType getType();
    SplitNotebook &getNotebook();
    void showFollowedChannels();

    void setPopupID(size_t id);
    std::optional<size_t> popupID() const;

    pajlada::Signals::NoArgSignal closed;

protected:
    void closeEvent(QCloseEvent *event) override;
    bool event(QEvent *event) override;
    void themeChangedEvent() override;

private:
    void addCustomTitlebarButtons();
    void addDebugStuff(
        std::map<QString, std::function<QString(std::vector<QString>)>>
            &actions);
    void addShortcuts() override;
    void addLayout();
    void onAccountSelected();
    void addMenuBar();

    WindowType type_;

    SplitNotebook *notebook_;
    LabelButton *userLabel_ = nullptr;
    std::shared_ptr<UpdateDialog> updateDialogHandle_;

    pajlada::Signals::SignalHolder signalHolder_;

    // this is only used on Windows and only on the main window, for the one used otherwise, see SplitNotebook in Notebook.hpp
    SvgButton *streamerModeTitlebarIcon_ = nullptr;
    void updateStreamerModeIcon();

    std::optional<size_t> popupID_;

#ifdef CHATTERINO_SUPPORTS_WINDOW_TRANSPARENCY
    void updateWindowTransparency();
#endif

    friend class Notebook;
};

}  // namespace chatterino
