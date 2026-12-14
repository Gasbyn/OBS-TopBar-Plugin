#include <obs-module.h>
#include <plugin-support.h>
#include <obs-frontend-api.h>
#include <obs.h>
#include <obs.hpp>

#include <QApplication>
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
#include <QTimer>
#include <QWidget>

#include <algorithm>

OBS_DECLARE_MODULE()
OBS_MODULE_USE_DEFAULT_LOCALE("gasbyn-obs-topbar", "en-US")

namespace {
constexpr auto kVersion = "1.2.3";

const QString kIdleButtonStyle = QStringLiteral(
    "QPushButton { color:#E8EDF4; background:#252B35; border:1px solid #424C5A;"
    " border-radius:8px; padding:4px 11px; font-size:10px; font-weight:650; }"
    "QPushButton:hover { background:#343D4B; border-color:#64748B; }"
    "QPushButton:pressed { background:#1A2029; }");

const QString kStreamActiveStyle = QStringLiteral(
    "QPushButton { color:#FFFFFF; background:#2563EB; border:1px solid #3B82F6;"
    " border-radius:8px; padding:4px 11px; font-size:10px; font-weight:750; }"
    "QPushButton:hover { background:#1D4ED8; border-color:#60A5FA; }"
    "QPushButton:pressed { background:#1E40AF; }");

const QString kRecordActiveStyle = QStringLiteral(
    "QPushButton { color:#FFFFFF; background:#DC2626; border:1px solid #EF4444;"
    " border-radius:8px; padding:4px 11px; font-size:10px; font-weight:750; }"
    "QPushButton:hover { background:#B91C1C; border-color:#F87171; }"
    "QPushButton:pressed { background:#991B1B; }");

const QString kVirtualCamActiveStyle = QStringLiteral(
    "QPushButton { color:#FFFFFF; background:#7C3AED; border:1px solid #8B5CF6;"
    " border-radius:8px; padding:4px 11px; font-size:10px; font-weight:750; }"
    "QPushButton:hover { background:#6D28D9; border-color:#A78BFA; }"
    "QPushButton:pressed { background:#5B21B6; }");

const QString kStreamTimerStyle = QStringLiteral(
    "QLabel { color:#BFDBFE; background:#172554; border:1px solid #1D4ED8;"
    " border-radius:7px; padding:4px 8px; font-size:9px; font-weight:750; }");

const QString kRecordTimerStyle = QStringLiteral(
    "QLabel { color:#FECACA; background:#450A0A; border:1px solid #B91C1C;"
    " border-radius:7px; padding:4px 8px; font-size:9px; font-weight:750; }");

QPointer<QMainWindow> g_mainWindow;
QPointer<QMenuBar> g_menuBar;
QPointer<QWidget> g_menuHost;
QPointer<QWidget> g_bar;
QPointer<QDockWidget> g_controlsDock;
QTimer *g_retryTimer = nullptr;
QTimer *g_updateTimer = nullptr;

QPushButton *g_streamButton = nullptr;
QPushButton *g_recordButton = nullptr;
QPushButton *g_virtualCamButton = nullptr;
QLabel *g_streamTimerLabel = nullptr;
QLabel *g_recordTimerLabel = nullptr;
QLabel *g_streamStatsLabel = nullptr;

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
    button->setMinimumHeight(28);
    button->setStyleSheet(kIdleButtonStyle);
    button->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    return button;
}

QLabel *makeTimerLabel(const QString &style, QWidget *parent)
{
    auto *label = new QLabel(parent);
    label->setAlignment(Qt::AlignCenter);
    label->setMinimumHeight(26);
    label->setStyleSheet(style);
    label->setVisible(false);
    label->setSizePolicy(QSizePolicy::Minimum, QSizePolicy::Fixed);
    return label;
}

void addSeparator(QHBoxLayout *layout, QWidget *parent)
{
    auto *line = new QFrame(parent);
    line->setFrameShape(QFrame::VLine);
    line->setFrameShadow(QFrame::Plain);
    line->setStyleSheet(QStringLiteral("QFrame { color:#46505D; margin:4px 2px; }"));
    layout->addWidget(line);
}

void updateUi()
{
    if (!g_bar)
        return;

    const bool streaming = obs_frontend_streaming_active();
    const bool recording = obs_frontend_recording_active();
    const bool virtualCamActive = obs_frontend_virtualcam_active();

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

    // Stream button: neutral while idle, blue while live.
    g_streamButton->setText(streaming ? QStringLiteral("■  Stop Stream")
                                      : QStringLiteral("●  Stream"));
    g_streamButton->setToolTip(streaming
        ? QStringLiteral("Stop the current stream")
        : QStringLiteral("Start streaming"));
    g_streamButton->setStyleSheet(streaming ? kStreamActiveStyle : kIdleButtonStyle);

    // Record button: neutral while idle, red while recording.
    g_recordButton->setText(recording ? QStringLiteral("■  Stop Recording")
                                      : QStringLiteral("●  Record"));
    g_recordButton->setToolTip(recording
        ? QStringLiteral("Stop the current recording")
        : QStringLiteral("Start recording"));
    g_recordButton->setStyleSheet(recording ? kRecordActiveStyle : kIdleButtonStyle);

    // Virtual camera has its own purple active state.
    g_virtualCamButton->setText(virtualCamActive
        ? QStringLiteral("●  Virtual Cam ON")
        : QStringLiteral("◉  Virtual Cam"));
    g_virtualCamButton->setToolTip(virtualCamActive
        ? QStringLiteral("Stop the OBS virtual camera")
        : QStringLiteral("Start the OBS virtual camera"));
    g_virtualCamButton->setStyleSheet(
        virtualCamActive ? kVirtualCamActiveStyle : kIdleButtonStyle);

    // Time indicators are intentionally hidden unless their output is active.
    g_streamTimerLabel->setVisible(streaming);
    if (streaming)
        g_streamTimerLabel->setText(QStringLiteral("LIVE  %1")
            .arg(formatElapsed(g_streamClock, true)));

    g_recordTimerLabel->setVisible(recording);
    if (recording)
        g_recordTimerLabel->setText(QStringLiteral("REC  %1")
            .arg(formatElapsed(g_recordClock, true)));

    // Stream-only telemetry. This uses OBS' own output counters and is sampled
    // by the single 1-second UI timer. No extra threads, encoders or frame hooks.
    g_streamStatsLabel->setVisible(streaming);
    if (streaming) {
        struct obs_video_info videoInfo = {};
        const bool hasVideoInfo = obs_get_video_info(&videoInfo);
        const double currentFps = obs_get_active_fps();
        const double targetFps = (hasVideoInfo && videoInfo.fps_den != 0)
            ? static_cast<double>(videoInfo.fps_num) / static_cast<double>(videoInfo.fps_den)
            : 0.0;

        OBSOutputAutoRelease streamOutput = obs_frontend_get_streaming_output();
        if (streamOutput) {
            const int droppedFrames = std::max(0, obs_output_get_frames_dropped(streamOutput));
            const int totalFrames = std::max(0, obs_output_get_total_frames(streamOutput));
            const double droppedPercent = totalFrames > 0
                ? (static_cast<double>(droppedFrames) / static_cast<double>(totalFrames)) * 100.0
                : 0.0;

            g_streamStatsLabel->setText(QStringLiteral("FPS %1/%2  ·  DROP %3 (%4%)")
                .arg(currentFps, 0, 'f', 1)
                .arg(targetFps, 0, 'f', 0)
                .arg(droppedFrames)
                .arg(droppedPercent, 0, 'f', 2));

            if (droppedPercent >= 1.0) {
                g_streamStatsLabel->setStyleSheet(QStringLiteral(
                    "QLabel { color:#FECACA; background:#450A0A; border:1px solid #B91C1C;"
                    " border-radius:7px; padding:4px 8px; font-size:9px; font-weight:750; }"));
            } else if (droppedPercent >= 0.1) {
                g_streamStatsLabel->setStyleSheet(QStringLiteral(
                    "QLabel { color:#FED7AA; background:#431407; border:1px solid #C2410C;"
                    " border-radius:7px; padding:4px 8px; font-size:9px; font-weight:750; }"));
            } else {
                g_streamStatsLabel->setStyleSheet(QStringLiteral(
                    "QLabel { color:#BBF7D0; background:#052E16; border:1px solid #15803D;"
                    " border-radius:7px; padding:4px 8px; font-size:9px; font-weight:750; }"));
            }
        } else {
            g_streamStatsLabel->setText(QStringLiteral("FPS %1  ·  DROP --")
                .arg(currentFps, 0, 'f', 1));
        }
    }
}

void onFrontendEvent(enum obs_frontend_event, void *)
{
    if (g_bar) {
        QMetaObject::invokeMethod(g_bar, [] { updateUi(); }, Qt::QueuedConnection);
    }
}

void createTopBar()
{
    if (g_bar)
        return;

    auto *window = static_cast<QMainWindow *>(obs_frontend_get_main_window());
    if (!window || !window->menuBar())
        return;

    auto *originalMenuBar = window->menuBar();
    g_mainWindow = window;

    // QMenuBar::setCornerWidget() only allocates the corner widget's sizeHint.
    // On narrow/portrait displays this squeezes the controls into a tiny corner.
    // Build a full-width menu host with a replacement QMenuBar on the left and
    // an expanding controls row on the right. Move the existing menu actions
    // (and their QMenus) to the replacement before QMainWindow replaces the old
    // menu widget, so the native OBS menus and their shortcuts remain intact.
    auto *menuHost = new QWidget(window);
    menuHost->setObjectName(QStringLiteral("gasbynObsMenuHost"));
    menuHost->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    auto *hostLayout = new QHBoxLayout(menuHost);
    hostLayout->setContentsMargins(0, 0, 0, 0);
    hostLayout->setSpacing(0);

    auto *menuBar = new QMenuBar(menuHost);
    menuBar->setNativeMenuBar(false);
    menuBar->setSizePolicy(QSizePolicy::Minimum, QSizePolicy::Fixed);
    const auto menuActions = originalMenuBar->actions();
    for (QAction *action : menuActions) {
        originalMenuBar->removeAction(action);
        if (QMenu *menu = action->menu()) {
            menu->setParent(menuBar);
            menuBar->addMenu(menu);
        } else {
            action->setParent(menuBar);
            menuBar->addAction(action);
        }
    }

    for (Qt::Corner corner : {Qt::TopLeftCorner, Qt::TopRightCorner}) {
        if (QWidget *cornerWidget = originalMenuBar->cornerWidget(corner)) {
            cornerWidget->setParent(menuBar);
            menuBar->setCornerWidget(cornerWidget, corner);
        }
    }

    g_menuBar = menuBar;
    hostLayout->addWidget(menuBar, 0);

    auto *bar = new QWidget(menuHost);
    bar->setObjectName(QStringLiteral("gasbynObsTopBar"));
    bar->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    bar->setStyleSheet(QStringLiteral(
        "QWidget#gasbynObsTopBar { background:transparent; }"));

    auto *layout = new QHBoxLayout(bar);
    layout->setContentsMargins(6, 1, 7, 1);
    layout->setSpacing(6);

    g_streamButton = makeButton(QStringLiteral("●  Stream"),
        QStringLiteral("Start or stop streaming"), bar);
    g_streamTimerLabel = makeTimerLabel(kStreamTimerStyle, bar);

    g_recordButton = makeButton(QStringLiteral("●  Record"),
        QStringLiteral("Start or stop recording"), bar);
    g_recordTimerLabel = makeTimerLabel(kRecordTimerStyle, bar);

    g_streamStatsLabel = new QLabel(bar);
    g_streamStatsLabel->setAlignment(Qt::AlignCenter);
    g_streamStatsLabel->setMinimumHeight(26);
    g_streamStatsLabel->setMinimumWidth(0);
    g_streamStatsLabel->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    g_streamStatsLabel->setStyleSheet(QStringLiteral(
        "QLabel { color:#BBF7D0; background:#052E16; border:1px solid #15803D;"
        " border-radius:7px; padding:4px 8px; font-size:9px; font-weight:750; }"));
    g_streamStatsLabel->setVisible(false);
    g_streamStatsLabel->setToolTip(QStringLiteral(
        "Live FPS and dropped frames from the OBS streaming output. Updated once per second."));

    g_virtualCamButton = makeButton(QStringLiteral("◉  Virtual Cam"),
        QStringLiteral("Start or stop the OBS virtual camera"), bar);

    layout->addWidget(g_streamButton);
    layout->addWidget(g_streamTimerLabel);
    layout->addWidget(g_streamStatsLabel);
    addSeparator(layout, bar);
    layout->addWidget(g_recordButton);
    layout->addWidget(g_recordTimerLabel);
    addSeparator(layout, bar);
    layout->addWidget(g_virtualCamButton);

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

    QObject::connect(g_virtualCamButton, &QPushButton::clicked, bar, [] {
        if (obs_frontend_virtualcam_active())
            obs_frontend_stop_virtualcam();
        else
            obs_frontend_start_virtualcam();
        updateUi();
    });

    // The control row gets all remaining horizontal space in the menu host.
    // Expanding buttons distribute themselves instead of being clipped at the edge.
    hostLayout->addWidget(bar, 1);
    window->setMenuWidget(menuHost);
    g_menuHost = menuHost;
    g_bar = bar;
    menuHost->show();
    bar->show();

    // Hide the original Controls dock to avoid showing duplicate controls.
    // Its previous visibility is restored when the plugin unloads.
    g_controlsDock = window->findChild<QDockWidget *>(QStringLiteral("controlsDock"));
    if (g_controlsDock) {
        g_controlsDockWasVisible = g_controlsDock->isVisible();
        g_controlsDock->hide();
    }

    g_updateTimer = new QTimer(bar);
    QObject::connect(g_updateTimer, &QTimer::timeout, bar, updateUi);
    g_updateTimer->start(1000);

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

    if (g_mainWindow && g_menuBar && g_menuHost) {
        // Detach the original menu bar before replacing the wrapper so Qt does
        // not destroy it with the old host.
        g_menuBar->setParent(g_mainWindow);
        g_mainWindow->setMenuWidget(g_menuBar);
        g_menuHost = nullptr; // QMainWindow owns and deletes the old host.
    }

    g_bar = nullptr;
    g_menuBar = nullptr;
    g_mainWindow = nullptr;
    g_controlsDock = nullptr;
    g_streamButton = nullptr;
    g_recordButton = nullptr;
    g_virtualCamButton = nullptr;
    g_streamTimerLabel = nullptr;
    g_recordTimerLabel = nullptr;
    g_streamStatsLabel = nullptr;

    blog(LOG_INFO, "[Gasbyn OBS TopBar] Unloaded");
}
