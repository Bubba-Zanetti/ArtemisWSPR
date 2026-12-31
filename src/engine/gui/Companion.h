#pragma once
#include <QDateTime>
#include <QIcon>
#include <QList>
#include <QObject>
#include <QSet>
#include <QWidget>

class QAction;
class QMenu;
class QPushButton;
class QSystemTrayIcon;

namespace artemiswspr {

// What the tray icon, taskbar button and mini window show. The main window fills it in.
struct CompanionState {
    enum Radio { NotConnected, Receiving, Transmitting, Tuning };
    struct Decode {
        QDateTime slotUtc;
        QString band, call;
        int snr = 0;
        int km = -1;                // -1 = not known
    };
    Radio radio = NotConnected;
    bool txEnabled = false;         // it may transmit without being asked again
    bool hopping = false;
    bool canHop = true;             // hopping can be switched now
    QString band;
    QString frequency;              // dial, or our own signal while transmitting
    QList<Decode> decodes;          // newest first, about the last hour
};

struct CompanionPrefs {
    bool mini = true;               // show the mini window while minimized
    bool dxAlert = false;
    int dxKm = 5000;
};

QColor companionColour(CompanionState::Radio radio);
QIcon companionIcon(CompanionState::Radio radio);
QString companionTooltip(const CompanionState& s, double secondsIntoSlot);   // Windows allows 127 characters
// The farthest of the new decodes at or beyond minKm, each call once per band; empty = none.
QString dxAlertText(const QList<CompanionState::Decode>& fresh, int minKm, QSet<QString>& told);

// Small and always on top: band, time slot, the last few stations and whether we transmit.
// Drag it anywhere; double-click for the full window. It can stop a transmission, never start one.
class MiniWindow : public QWidget {
    Q_OBJECT
public:
    explicit MiniWindow(QMenu* menu);
    void setState(const CompanionState& s);
    void setClockForTest(qint64 epochMs) { m_testNow = epochMs; }
    void showInPlace();             // where it was last, if that is still on a screen

signals:
    void openRequested();
    void disableTxRequested();

protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void mouseDoubleClickEvent(QMouseEvent*) override;
    void contextMenuEvent(QContextMenuEvent*) override;

private:
    CompanionState m_state;
    QMenu* m_menu;
    QPushButton* m_stop;
    QPoint m_grab;
    bool m_dragging = false;
    qint64 m_testNow = 0;
};

// The tray icon and its menu, the progress bar on the taskbar button, and the mini window.
class Companion : public QObject {
    Q_OBJECT
public:
    explicit Companion(QWidget* mainWindow);
    ~Companion() override;

    void start();                   // the main window is on screen
    void stop();                    // it is closing
    void setPrefs(const CompanionPrefs& p);
    const CompanionPrefs& prefs() const { return m_prefs; }
    void setState(const CompanionState& s);     // call about once a second too, for the clock
    void setMinimized(bool on);
    void announce(const QList<CompanionState::Decode>& fresh);
    MiniWindow* mini() const { return m_mini; }
    QSystemTrayIcon* tray() const { return m_tray; }

signals:
    void openRequested();
    void disableTxRequested();
    void hopRequested(bool on);
    void quitRequested();
    void prefsChanged();

private:
    void showTaskbar();

    QWidget* m_main;
    QMenu* m_menu;
    QAction* m_disableTx;
    QAction* m_hop;
    QAction* m_showMini;
    QSystemTrayIcon* m_tray;
    MiniWindow* m_mini;
    CompanionPrefs m_prefs;
    CompanionState m_state;
    QSet<QString> m_told;
    int m_iconFor = -1;
    bool m_started = false;
    bool m_minimized = false;
    void* m_taskbar = nullptr;      // ITaskbarList3
};

} // namespace artemiswspr
