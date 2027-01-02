// SPDX-License-Identifier: LicenseRef-REE-2.0
#pragma once

#include <QObject>
#include <QSocketNotifier>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <memory>

namespace hop {

// A game controller as plain actions, for the games in Now playing. Linux reads the kernel's joystick device
// (/dev/input/js*, no extra library), Windows asks XInput. Both give the same action names, so the screen does not
// care which one it is: "left" "right" "up" "down" (d-pad or left stick), "a" "b" "x" "y", "lb" "rb", "start" "back".
// Holding left, right or down repeats like a key. Controllers that do not follow the Xbox layout still work for the
// d-pad and the first four buttons.
class Gamepad : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool connected READ connected NOTIFY connectedChanged)
    Q_PROPERTY(QString name READ name NOTIFY connectedChanged)
    Q_PROPERTY(bool gameActive READ gameActive NOTIFY gameActiveChanged)           // a game on screen has the controller to itself (menus must not react then)
    Q_PROPERTY(QStringList recentEvents READ recentEvents NOTIFY eventsChanged)   // the last 20 raw controller events, for diagnostics
public:
    explicit Gamepad(QObject *parent = nullptr);
    ~Gamepad() override;

    bool connected() const { return m_connected; }
    QString name() const { return m_name; }
    // Only look for a controller while something wants it (Now playing's games); nothing is opened otherwise.
    Q_INVOKABLE void setListening(bool on);
    // Menu navigation also wants the controller (and "up" repeats like the other directions then). A game that is listening still has it first.
    void setNavigation(bool on);
    bool navigation() const { return m_nav; }
    bool gameActive() const { return m_listening; }

    QStringList recentEvents() const { return m_events; }

    // Where a controller keeps its buttons. Linux numbers them by the driver, and the numbers differ between makers: on an Xbox 360 pad 6 and 7
    // are back and start, on a DualShock, DualSense or Switch Pro pad they are the triggers (back and start are 8/9 or 9/10). The layouts of the
    // common pads come from RetroArch's controller profiles (retroarch-joypad-autoconfig, MIT); anything else is treated as an Xbox 360 pad.
    // a b x y are the Xbox names (a = the bottom button); hatX/hatY are the axes of the d-pad (the stick is always axes 0 and 1).
    struct Layout { int a, b, x, y, lb, rb, back, start, hatX, hatY; };
    static Layout layoutFor(const QString &deviceName);
    static QString actionForButton(const Layout &layout, int button);   // "" when the button means nothing here

    // for tests and for the keyboard-free paths: behaves as if the controller did this
    void feedAction(const QString &action, bool down);
    // A controller was plugged in or removed (name "" = none). Android learns this from its activity; also for tests.
    void setDevice(const QString &name);
    void logEvent(const QString &text);
    // Android: the activity (HopActivity.java) reports controller events here; the one Gamepad that is listening gets them.
    static Gamepad *instance() { return s_instance; }
#if defined(Q_OS_ANDROID)
    void registerAndroid();
    static void androidSetListening(bool on);
#endif

signals:
    void eventsChanged();
    void connectedChanged();
    void gameActiveChanged();
    void pressed(const QString &action);
    void released(const QString &action);   // for games that hold a button (pinball flippers)

private:
    void scan();
    void readLinux();
    void pollWindows();
    void hold(const QString &action, bool down);
    void repeatTick();
    void setConnected(bool c, const QString &name = {});

    static Gamepad *s_instance;
    QStringList m_events;
    bool m_connected = false, m_listening = false, m_nav = false, m_open = false;
    void applyListening();
    QString m_name;
    QTimer m_scan, m_repeat;
    QString m_held;          // the direction being held, for auto-repeat
    int m_repeatPhase = 0;
    int m_fd = -1;
    std::unique_ptr<QSocketNotifier> m_notifier;
    bool m_axisDir[4] = {false, false, false, false};   // left, right, up, down from the stick / d-pad axes
    quint16 m_winButtons = 0;
    Layout m_layout{0, 1, 2, 3, 4, 5, 6, 7, 6, 7};
};

} // namespace hop
