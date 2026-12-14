#include <obs-module.h>
#include <plugin-support.h>
#include <obs-frontend-api.h>
#include <obs.h>

#include <QAction>
#include <QApplication>
#include <QDateTime>
#include <QDockWidget>
#include <QElapsedTimer>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QMainWindow>
#include <QMenu>
#include <QMenuBar>
#include <QMetaObject>
#include <QPointer>
#include <QPushButton>
#include <QSizePolicy>
#include <QStringList>
#include <QTimer>
#include <QWidget>

#include <algorithm>

OBS_DECLARE_MODULE()
OBS_MODULE_USE_DEFAULT_LOCALE("gasbyn-obs-topbar", "en-US")

namespace {
constexpr auto kVersion = "1.1.2";
const QString kOrange = QStringLiteral("#FF822E");

QPointer<QMainWindow> g_mainWindow;
QPointer<QMenuBar> g_menuBar;
QPointer<QWidget> g_bar;
QPointer<QDockWidget> g_controlsDock;
QTimer *g_retryTimer = nullptr;
QTimer *g_updateTimer = nullptr;

QPushButton *g_streamButton = nullptr;
QPushButton *g_recordButton = nullptr;
QPushButton *g_replayButton = nullptr;
QPushButton *g_virtualCamButton = nullptr;
QPushButton *g_studioButton = nullptr;
QLabel *g_statusLabel = nullptr;

QElapsedTimer g_streamClock;
QElapsedTimer g_recordClock;
bool g_wasStreaming = false;
bool g_wasRecording = false;
bool g_controlsDockWasVisible = false;

QString formatElapsed(const QElapsedTimer &timer, bool active)
{
    if (!active || !timer.isValid())
        return QStringLiteral("00:00:00");

    const qint64 seconds = std::max<qint64>(0, timer.elapsed() / 1000);
    const qint64 hours = seconds / 3600;
    const qint64 minutes = (seconds % 3600) / 60;
    const qint64 remainingSeconds = seconds % 60;

    return QStringLiteral("%1:%2:%3")
        .arg(hours, 2, 10, QLatin1Char('0'))
        .arg(minutes, 2, 10, QLatin1Char('0'))
        .arg(remainingSeconds, 2, 10, QLatin1Char('0'));
}

QPushButton *makeButton(const QString &text, const QString &tooltip, QWidget *parent)
{
    auto *button = new QPushButton(text, parent);
    button->setToolTip(tooltip);
    button->setCursor(Qt::PointingHandCursor);
    button->setFocusPolicy(Qt::NoFocus);
    button->setMinimumHeight(24);
    button->setSizePolicy(QSizePolicy::Minimum, QSizePolicy::Fixed);
    button->setStyleSheet(QStringLiteral(
        "QPushButton { color:#eeeeee; background:#30343a; border:1px solid #4b5159;"
        " border-radius:4px; padding:2px 7px; font-size:9px; font-weight:600; }"
        "QPushButton:hover { background:#444b53; border-color:#707984; }"
        "QPushButton:pressed { background:#202328; }"));
    return button;
}

void addSeparator(QHBoxLayout *layout, QWidget *parent)
{
    auto *line = new QFrame(parent);
    line->setFrameShape(QFrame::VLine);
    line->setFrameShadow(QFrame::Plain);
    line->setStyleSheet(QStringLiteral("QFrame { color:#565b62; }"));
    layout->addWidget(line);
}

void applyButtonState(QPushButton *button, bool active, const QString &idleText,
                      const QString &activeText, const QString &activeColor)
{
    if (!button)
        return;

    button->setText(active ? activeText : idleText);
    if (active) {
        button->setStyleSheet(QStringLiteral(
            "QPushButton { color:#171717; background:%1; border:1px solid %1;"
            " border-radius:4px; padding:2px 7px; font-size:9px; font-weight:700; }"
            "QPushButton:hover { background:#ffa15b; }").arg(activeColor));
    } else {
        button->setStyleSheet(QStringLiteral(
            "QPushButton { color:#eeeeee; background:#30343a; border:1px solid #4b5159;"
            " border-radius:4px; padding:2px 7px; font-size:9px; font-weight:600; }"
            "QPushButton:hover { background:#444b53; border-color:#707984; }"));
    }
}

void updateUi()
{
    if (!g_bar)
        return;

    const bool streaming = obs_frontend_streaming_active();
    const bool recording = obs_frontend_recording_active();
    const bool replayActive = obs_frontend_replay_buffer_active();
    const bool virtualCamActive = obs_frontend_virtualcam_active();
    const bool studioActive = obs_frontend_preview_program_mode_active();

    if (streaming && !g_wasStreaming)
        g_streamClock.start();
    if (!streaming)
        g_streamClock.invalidate();

    if (recording && !g_wasRecording)
        g_recordClock.start();
    if (!recording)
        g_recordClock.invalidate();

    g_wasStreaming = streaming;
    g_wasRecording = recording;

    applyButtonState(g_streamButton, streaming, QStringLiteral("● LIVE"),
                     QStringLiteral("■ LIVE"), QStringLiteral("#e34b4b"));
    applyButtonState(g_recordButton, recording, QStringLiteral("● REC"),
                     QStringLiteral("■ REC"), QStringLiteral("#e34b4b"));
    applyButtonState(g_virtualCamButton, virtualCamActive, QStringLiteral("Virtual Cam"),
                     QStringLiteral("Cam ON"), kOrange);
    applyButtonState(g_studioButton, studioActive, QStringLiteral("Studio"),
                     QStringLiteral("Studio ON"), kOrange);

    if (g_replayButton) {
        g_replayButton->setText(replayActive ? QStringLiteral("Save Replay")
                                             : QStringLiteral("Replay"));
        g_replayButton->setToolTip(replayActive
            ? QStringLiteral("Save the current replay. Right-click for Replay Buffer options.")
            : QStringLiteral("Start the Replay Buffer. Right-click for Replay Buffer options."));
        g_replayButton->setStyleSheet(replayActive
            ? QStringLiteral("QPushButton { color:#171717; background:%1; border:1px solid %1;"
                             " border-radius:4px; padding:2px 7px; font-size:9px; font-weight:700; }"
                             "QPushButton:hover { background:#ffa15b; }").arg(kOrange)
            : QStringLiteral("QPushButton { color:#eeeeee; background:#30343a; border:1px solid #4b5159;"
                             " border-radius:4px; padding:2px 7px; font-size:9px; font-weight:600; }"
                             "QPushButton:hover { background:#444b53; border-color:#707984; }"));
    }

    obs_video_info videoInfo{};
    QString fpsText = QStringLiteral("FPS --/--");
    if (obs_get_video_info(&videoInfo) && videoInfo.fps_den != 0) {
        const double targetFps = static_cast<double>(videoInfo.fps_num) /
                                 static_cast<double>(videoInfo.fps_den);
        fpsText = QStringLiteral("FPS %1/%2")
            .arg(obs_get_active_fps(), 0, 'f', 1)
            .arg(targetFps, 0, 'f', 0);
    }

    QStringList statusParts;
    if (streaming)
        statusParts << QStringLiteral("LIVE %1").arg(formatElapsed(g_streamClock, true));
    if (recording)
        statusParts << QStringLiteral("REC %1").arg(formatElapsed(g_recordClock, true));
    statusParts << fpsText
                << QStringLiteral("LAG %1").arg(static_cast<qulonglong>(obs_get_lagged_frames()));

    g_statusLabel->setText(statusParts.join(QStringLiteral("  ·  ")));
    g_statusLabel->setToolTip(QStringLiteral(
        "Live elapsed: %1\nRecording elapsed: %2\nLagged frames since OBS launch: %3")
        .arg(formatElapsed(g_streamClock, streaming))
        .arg(formatElapsed(g_recordClock, recording))
        .arg(static_cast<qulonglong>(obs_get_lagged_frames())));
}

void onFrontendEvent(enum obs_frontend_event, void *)
{
    if (g_bar) {
        QMetaObject::invokeMethod(g_bar, [] { updateUi(); }, Qt::QueuedConnection);
    }
}

void showReplayMenu()
{
    if (!g_replayButton)
        return;

    QMenu menu(g_replayButton);
    QAction *startAction = menu.addAction(QStringLiteral("Start Replay Buffer"));
    QAction *saveAction = menu.addAction(QStringLiteral("Save Replay"));
    QAction *stopAction = menu.addAction(QStringLiteral("Stop Replay Buffer"));

    const bool active = obs_frontend_replay_buffer_active();
    startAction->setEnabled(!active);
    saveAction->setEnabled(active);
    stopAction->setEnabled(active);

    QAction *selected = menu.exec(g_replayButton->mapToGlobal(
        QPoint(0, g_replayButton->height())));
    if (selected == startAction)
        obs_frontend_replay_buffer_start();
    else if (selected == saveAction)
        obs_frontend_replay_buffer_save();
    else if (selected == stopAction)
        obs_frontend_replay_buffer_stop();

    updateUi();
}

void createTopBar()
{
    if (g_bar)
        return;

    auto *window = static_cast<QMainWindow *>(obs_frontend_get_main_window());
    if (!window || !window->menuBar())
        return;

    auto *menuBar = window->menuBar();
    g_mainWindow = window;
    g_menuBar = menuBar;

    auto *bar = new QWidget(menuBar);
    bar->setObjectName(QStringLiteral("gasbynObsTopBar"));
    bar->setSizePolicy(QSizePolicy::Minimum, QSizePolicy::Fixed);
    bar->setStyleSheet(QStringLiteral("QWidget#gasbynObsTopBar { background:transparent; }"));

    auto *layout = new QHBoxLayout(bar);
    layout->setContentsMargins(5, 1, 5, 1);
    layout->setSpacing(4);

    g_streamButton = makeButton(QStringLiteral("● LIVE"),
        QStringLiteral("Start or stop streaming"), bar);
    g_recordButton = makeButton(QStringLiteral("● REC"),
        QStringLiteral("Start or stop recording"), bar);
    g_replayButton = makeButton(QStringLiteral("Replay"),
        QStringLiteral("Start Replay Buffer or save a replay. Right-click for more options."), bar);
    g_virtualCamButton = makeButton(QStringLiteral("Virtual Cam"),
        QStringLiteral("Start or stop the OBS virtual camera"), bar);
    g_studioButton = makeButton(QStringLiteral("Studio"),
        QStringLiteral("Enable or disable Studio Mode"), bar);

    g_statusLabel = new QLabel(QStringLiteral("FPS --/--  ·  LAG 0"), bar);
    g_statusLabel->setMinimumWidth(140);
    g_statusLabel->setAlignment(Qt::AlignVCenter | Qt::AlignLeft);
    g_statusLabel->setStyleSheet(QStringLiteral(
        "QLabel { color:#d5d9dd; padding:0 4px; font-size:9px; }"));

    layout->addWidget(g_streamButton);
    layout->addWidget(g_recordButton);
    addSeparator(layout, bar);
    layout->addWidget(g_replayButton);
    layout->addWidget(g_virtualCamButton);
    layout->addWidget(g_studioButton);
    addSeparator(layout, bar);
    layout->addWidget(g_statusLabel);

    QObject::connect(g_streamButton, &QPushButton::clicked, bar, [] {
        if (obs_frontend_streaming_active())
            obs_frontend_streaming_stop();
        else
            obs_frontend_streaming_start();
        updateUi();
    });

    QObject::connect(g_recordButton, &QPushButton::clicked, bar, [] {
        if (obs_frontend_recording_active())
            obs_frontend_recording_stop();
        else
            obs_frontend_recording_start();
        updateUi();
    });

    QObject::connect(g_replayButton, &QPushButton::clicked, bar, [] {
        if (obs_frontend_replay_buffer_active())
            obs_frontend_replay_buffer_save();
        else
            obs_frontend_replay_buffer_start();
        updateUi();
    });
    g_replayButton->setContextMenuPolicy(Qt::CustomContextMenu);
    QObject::connect(g_replayButton, &QPushButton::customContextMenuRequested,
                     bar, [](const QPoint &) { showReplayMenu(); });

    QObject::connect(g_virtualCamButton, &QPushButton::clicked, bar, [] {
        if (obs_frontend_virtualcam_active())
            obs_frontend_stop_virtualcam();
        else
            obs_frontend_start_virtualcam();
        updateUi();
    });

    QObject::connect(g_studioButton, &QPushButton::clicked, bar, [] {
        obs_frontend_set_preview_program_mode(!obs_frontend_preview_program_mode_active());
        updateUi();
    });

    // QMenuBar::setCornerWidget is the supported Qt API for placing a
    // real QWidget at the right edge of the native menu bar. A QWidgetAction
    // added to QMenuBar can be rendered as an ordinary menu action instead
    // of embedding its default widget, so do not use QWidgetAction here.
    menuBar->setCornerWidget(bar, Qt::TopRightCorner);
    g_bar = bar;
    bar->show();
    bar->adjustSize();

    // Hide the original Controls dock to avoid showing duplicate controls.
    // Its previous visibility is restored when the plugin unloads.
    g_controlsDock = window->findChild<QDockWidget *>(QStringLiteral("controlsDock"));
    if (g_controlsDock) {
        g_controlsDockWasVisible = g_controlsDock->isVisible();
        g_controlsDock->hide();
    }

    g_updateTimer = new QTimer(bar);
    QObject::connect(g_updateTimer, &QTimer::timeout, bar, updateUi);
    g_updateTimer->start(500);

    updateUi();
    obs_log(LOG_INFO, "[Gasbyn OBS TopBar] Top menu controls created");
}

void tryCreateTopBar()
{
    if (!g_bar)
        createTopBar();
    if (g_bar && g_retryTimer)
        g_retryTimer->stop();
}
} // namespace

bool obs_module_load(void)
{
    blog(LOG_INFO, "[Gasbyn OBS TopBar] Loading version %s", kVersion);
    obs_frontend_add_event_callback(onFrontendEvent, nullptr);

    g_retryTimer = new QTimer(QApplication::instance());
    g_retryTimer->setInterval(500);
    QObject::connect(g_retryTimer, &QTimer::timeout, tryCreateTopBar);
    g_retryTimer->start();
    QTimer::singleShot(0, tryCreateTopBar);
    return true;
}

void obs_module_unload(void)
{
    obs_frontend_remove_event_callback(onFrontendEvent, nullptr);

    if (g_retryTimer) {
        g_retryTimer->stop();
        g_retryTimer->deleteLater();
        g_retryTimer = nullptr;
    }

    if (g_updateTimer) {
        g_updateTimer->stop();
        g_updateTimer = nullptr;
    }

    if (g_controlsDock)
        g_controlsDock->setVisible(g_controlsDockWasVisible);

    if (g_menuBar && g_bar) {
        g_menuBar->setCornerWidget(nullptr, Qt::TopRightCorner);
        g_bar->deleteLater();
    }

    g_bar = nullptr;
    g_menuBar = nullptr;
    g_mainWindow = nullptr;
    g_controlsDock = nullptr;
    g_streamButton = nullptr;
    g_recordButton = nullptr;
    g_replayButton = nullptr;
    g_virtualCamButton = nullptr;
    g_studioButton = nullptr;
    g_statusLabel = nullptr;

    blog(LOG_INFO, "[Gasbyn OBS TopBar] Unloaded");
}
