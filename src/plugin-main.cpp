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
constexpr auto kVersion = "1.2.8";

const QString kIdleButtonStyle = QStringLiteral(
    "QPushButton { color:#E8EDF4; background:#252B35; border:1px solid #424C5A;"
    " border-radius:7px; padding:2px 6px; font-size:9px; font-weight:650; }"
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
    " border-radius:5px; padding:1px 3px; font-size:8px; font-weight:750; }");

const QString kRecordTimerStyle = QStringLiteral(
    "QLabel { color:#FECACA; background:#450A0A; border:1px solid #B91C1C;"
    " border-radius:5px; padding:1px 3px; font-size:8px; font-weight:750; }");

QPointer<QMainWindow> g_mainWindow;
QPointer<QWidget> g_bar;
QPointer<QMenuBar> g_menuBar;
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
    button->setMinimumHeight(24);
    button->setMaximumHeight(26);
    button->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    button->setStyleSheet(kIdleButtonStyle);
    button->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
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

    // Stream and record buttons remain fixed-width; the adjacent timer slots
    // are always reserved but visually transparent until their output is active.
    g_streamButton->setText(streaming ? QStringLiteral("■") : QStringLiteral("●"));
    g_streamTimerLabel->setText(streaming ? formatElapsed(g_streamClock, true) : QString());
    g_streamTimerLabel->setStyleSheet(streaming ? kStreamTimerStyle : QStringLiteral(
        "QLabel { color:transparent; background:transparent; border:0px; padding:0px; }"));

    g_streamButton->setToolTip(streaming
        ? QStringLiteral("Stop the current stream")
        : QStringLiteral("Start streaming"));
    g_streamButton->setStyleSheet(streaming ? kStreamActiveStyle : kIdleButtonStyle);

    g_recordButton->setText(recording ? QStringLiteral("■") : QStringLiteral("●"));
    g_recordTimerLabel->setText(recording ? formatElapsed(g_recordClock, true) : QString());
    g_recordTimerLabel->setStyleSheet(recording ? kRecordTimerStyle : QStringLiteral(
        "QLabel { color:transparent; background:transparent; border:0px; padding:0px; }"));

    g_recordButton->setToolTip(recording
        ? QStringLiteral("Stop the current recording")
        : QStringLiteral("Start recording"));
    g_recordButton->setStyleSheet(recording ? kRecordActiveStyle : kIdleButtonStyle);

    // Virtual camera has its own purple active state.
    g_virtualCamButton->setText(virtualCamActive ? QStringLiteral("●") : QStringLiteral("◉"));
    g_virtualCamButton->setToolTip(virtualCamActive
        ? QStringLiteral("Stop the OBS virtual camera")
        : QStringLiteral("Start the OBS virtual camera"));
    g_virtualCamButton->setStyleSheet(
        virtualCamActive ? kVirtualCamActiveStyle : kIdleButtonStyle);

    // Stream-only telemetry. The slot stays reserved even while idle, so the
    // menu corner widget never changes width when a stream starts or stops.
    // Counters are read only while streaming, once per second.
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

            g_streamStatsLabel->setText(QStringLiteral("%1 FPS · D%2")
                .arg(currentFps, 0, 'f', 0)
                .arg(droppedFrames));

            if (droppedPercent >= 1.0) {
                g_streamStatsLabel->setStyleSheet(QStringLiteral(
                    "QLabel { color:#FECACA; background:#450A0A; border:1px solid #B91C1C;"
                    " border-radius:5px; padding:1px 3px; font-size:8px; font-weight:750; }"));
            } else if (droppedPercent >= 0.1) {
                g_streamStatsLabel->setStyleSheet(QStringLiteral(
                    "QLabel { color:#FED7AA; background:#431407; border:1px solid #C2410C;"
                    " border-radius:5px; padding:1px 3px; font-size:8px; font-weight:750; }"));
            } else {
                g_streamStatsLabel->setStyleSheet(QStringLiteral(
                    "QLabel { color:#BBF7D0; background:#052E16; border:1px solid #15803D;"
                    " border-radius:5px; padding:1px 3px; font-size:8px; font-weight:750; }"));
            }
        } else {
            g_streamStatsLabel->setText(QStringLiteral("%1 FPS · D--")
                .arg(currentFps, 0, 'f', 0));
        }
    } else {
        // Keep the reserved stats slot invisible without removing it from the
        // layout. This prevents a width jump when streaming is toggled.
        g_streamStatsLabel->setText(QString());
        g_streamStatsLabel->setStyleSheet(QStringLiteral(
            "QLabel { color:transparent; background:transparent; border:0px; padding:0px; }"));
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

    // Keep OBS' native QMenuBar and all menu actions untouched. A compact
    // corner widget places the controls on the SAME row, immediately after Help.
    // Fixed-size controls keep the menu readable on portrait/narrow displays.
    auto *menuBar = window->menuBar();
    g_menuBar = menuBar;

    auto *bar = new QWidget(menuBar);
    bar->setObjectName(QStringLiteral("gasbynObsTopBar"));
    bar->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    bar->setStyleSheet(QStringLiteral(
        "QWidget#gasbynObsTopBar { background:transparent; }"));

    auto *layout = new QHBoxLayout(bar);
    layout->setContentsMargins(3, 0, 3, 0);
    layout->setSpacing(2);

    // Compact icon controls; timers and telemetry have reserved fixed-width
    // slots so the right-side menu corner never grows when stream/record starts.
    g_streamButton = makeButton(QStringLiteral("●"),
        QStringLiteral("Start or stop streaming"), bar);
    g_streamTimerLabel = makeTimerLabel(kStreamTimerStyle, bar);
    g_streamTimerLabel->setFixedSize(64, 22);
    g_streamTimerLabel->setVisible(true);

    g_recordButton = makeButton(QStringLiteral("●"),
        QStringLiteral("Start or stop recording"), bar);
    g_recordTimerLabel = makeTimerLabel(kRecordTimerStyle, bar);
    g_recordTimerLabel->setFixedSize(64, 22);
    g_recordTimerLabel->setVisible(true);

    g_streamStatsLabel = new QLabel(bar);
    g_streamStatsLabel->setAlignment(Qt::AlignCenter);
    g_streamStatsLabel->setFixedSize(84, 22);
    g_streamStatsLabel->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    g_streamStatsLabel->setStyleSheet(QStringLiteral(
        "QLabel { color:#BBF7D0; background:#052E16; border:1px solid #15803D;"
        " border-radius:5px; padding:1px 3px; font-size:8px; font-weight:750; }"));
    g_streamStatsLabel->setToolTip(QString());

    g_virtualCamButton = makeButton(QStringLiteral("◉"),
        QStringLiteral("Start or stop the OBS virtual camera"), bar);

    g_streamButton->setFixedSize(30, 22);
    g_recordButton->setFixedSize(30, 22);
    g_virtualCamButton->setFixedSize(34, 22);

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

    // Place the compact controls directly after Help on the native menu row.
    menuBar->setCornerWidget(bar, Qt::TopRightCorner);
    g_bar = bar;
    bar->show();
    bar->adjustSize();
    bar->setFixedSize(bar->sizeHint());
    menuBar->updateGeometry();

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
    g_virtualCamButton = nullptr;
    g_streamTimerLabel = nullptr;
    g_recordTimerLabel = nullptr;
    g_streamStatsLabel = nullptr;

    blog(LOG_INFO, "[Gasbyn OBS TopBar] Unloaded");
}
