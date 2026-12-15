#include <obs-module.h>
#include <plugin-support.h>
#include <obs-frontend-api.h>
#include <obs.h>
#include <obs.hpp>
#include <util/platform.h>

#include <QApplication>
#include <QDockWidget>
#include <QAction>
#include <QRect>
#include <QElapsedTimer>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QMainWindow>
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
constexpr auto kVersion = "1.3.3";

const QString kButtonIdle = QStringLiteral(
    "QPushButton { color:#DCE3EC; background:#252B35; border:1px solid #46515F;"
    " border-radius:5px; padding:2px 7px; font-size:9px; font-weight:650; }"
    "QPushButton:hover { color:#FFFFFF; background:#343E4B; border-color:#718096; }"
    "QPushButton:pressed { background:#171C24; }");

const QString kButtonStreamActive = QStringLiteral(
    "QPushButton { color:#FFFFFF; background:#2563EB; border:1px solid #3B82F6;"
    " border-radius:5px; padding:2px 7px; font-size:9px; font-weight:750; }"
    "QPushButton:hover { background:#1D4ED8; border-color:#60A5FA; }"
    "QPushButton:pressed { background:#1E40AF; }");

const QString kButtonRecordActive = QStringLiteral(
    "QPushButton { color:#FFFFFF; background:#DC2626; border:1px solid #EF4444;"
    " border-radius:5px; padding:2px 7px; font-size:9px; font-weight:750; }"
    "QPushButton:hover { background:#B91C1C; border-color:#F87171; }"
    "QPushButton:pressed { background:#991B1B; }");

const QString kButtonCamActive = QStringLiteral(
    "QPushButton { color:#FFFFFF; background:#7C3AED; border:1px solid #8B5CF6;"
    " border-radius:5px; padding:2px 7px; font-size:9px; font-weight:750; }"
    "QPushButton:hover { background:#6D28D9; border-color:#A78BFA; }"
    "QPushButton:pressed { background:#5B21B6; }");

const QString kStatusLabelStyle = QStringLiteral(
    "QLabel { color:#C8D0DA; background:transparent; border:0px;"
    " padding:0px 2px; font-size:9px; font-weight:500; }");

QPointer<QMainWindow> g_mainWindow;
QPointer<QWidget> g_bar;
QPointer<QMenuBar> g_menuBar;
QPointer<QDockWidget> g_controlsDock;
QTimer *g_retryTimer = nullptr;
QTimer *g_updateTimer = nullptr;
os_cpu_usage_info_t *g_cpuUsage = nullptr;

QPushButton *g_streamButton = nullptr;
QPushButton *g_recordButton = nullptr;
QPushButton *g_virtualCamButton = nullptr;

QLabel *g_streamTime = nullptr;
QLabel *g_recordTime = nullptr;
QLabel *g_droppedLabel = nullptr;
QLabel *g_cpuLabel = nullptr;
QLabel *g_fpsLabel = nullptr;

QElapsedTimer g_streamClock;
QElapsedTimer g_recordClock;
bool g_wasStreaming = false;
bool g_wasRecording = false;
bool g_controlsDockWasVisible = false;
int g_nativeMenuRight = 0;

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

QPushButton *makeButton(const QString &text, const QString &tooltip,
                        int width, QWidget *parent)
{
    auto *button = new QPushButton(text, parent);
    button->setToolTip(tooltip);
    button->setCursor(Qt::PointingHandCursor);
    button->setFocusPolicy(Qt::NoFocus);
    button->setFixedSize(width, 24);
    button->setStyleSheet(kButtonIdle);
    return button;
}

QLabel *makeStatusLabel(const QString &text, int width, QWidget *parent,
                        Qt::Alignment alignment = Qt::AlignCenter)
{
    auto *label = new QLabel(text, parent);
    label->setAlignment(alignment | Qt::AlignVCenter);
    label->setFixedSize(width, 24);
    label->setStyleSheet(kStatusLabelStyle);
    label->setToolTip(QString());
    return label;
}

void addSeparator(QHBoxLayout *layout, QWidget *parent)
{
    auto *line = new QFrame(parent);
    line->setFrameShape(QFrame::VLine);
    line->setFrameShadow(QFrame::Plain);
    line->setFixedWidth(1);
    line->setFixedHeight(15);
    line->setStyleSheet(QStringLiteral("QFrame { color:#46505D; background:#46505D; }"));
    layout->addWidget(line);
}

void updateTopBarGeometry()
{
    if (!g_menuBar || !g_bar)
        return;

    // Fill the free area after the native menu actions. The leading layout
    // stretch then pins the complete control cluster to the right edge.
    // g_nativeMenuRight is measured before installing this corner widget.
    // Reusing that stable native-menu boundary avoids a feedback loop where
    // growing the corner widget would otherwise push the menu actions left.
    const int rightEdge = g_menuBar->contentsRect().right() + 1;
    const int availableWidth = std::max(0, rightEdge - g_nativeMenuRight - 4);
    if (availableWidth > 0 && g_bar->width() != availableWidth)
        g_bar->setFixedWidth(availableWidth);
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

    // Stream and Record controls now occupy the former LIVE/REC badge positions.
    // Their button captions and colors show the current state; timers stay adjacent.
    g_streamButton->setText(streaming ? QStringLiteral("■ LIVE")
                                      : QStringLiteral("● Stream"));
    g_streamButton->setToolTip(streaming ? QStringLiteral("Stop streaming")
                                         : QStringLiteral("Start streaming"));
    g_streamButton->setStyleSheet(streaming ? kButtonStreamActive : kButtonIdle);
    g_streamTime->setText(formatElapsed(g_streamClock, streaming));

    g_recordButton->setText(recording ? QStringLiteral("■ REC")
                                      : QStringLiteral("● Record"));
    g_recordButton->setToolTip(recording ? QStringLiteral("Stop recording")
                                         : QStringLiteral("Start recording"));
    g_recordButton->setStyleSheet(recording ? kButtonRecordActive : kButtonIdle);
    g_recordTime->setText(formatElapsed(g_recordClock, recording));

    g_virtualCamButton->setText(virtualCamActive ? QStringLiteral("● Cam ON")
                                                 : QStringLiteral("◉ Virtual Cam"));
    g_virtualCamButton->setToolTip(virtualCamActive ? QStringLiteral("Stop virtual camera")
                                                    : QStringLiteral("Start virtual camera"));
    g_virtualCamButton->setStyleSheet(virtualCamActive ? kButtonCamActive : kButtonIdle);

    // Query OBS' lightweight CPU sampler once per second, matching its native
    // status bar. No polling thread or per-frame callback is created by the plugin.
    if (g_cpuUsage) {
        const double cpu = os_cpu_usage_info_query(g_cpuUsage);
        g_cpuLabel->setText(QStringLiteral("CPU: %1%").arg(cpu, 0, 'f', 1));
    } else {
        g_cpuLabel->setText(QStringLiteral("CPU: --"));
    }

    struct obs_video_info videoInfo = {};
    const bool hasVideoInfo = obs_get_video_info(&videoInfo);
    const double currentFps = obs_get_active_fps();
    const double targetFps = (hasVideoInfo && videoInfo.fps_den != 0)
        ? static_cast<double>(videoInfo.fps_num) / static_cast<double>(videoInfo.fps_den)
        : 0.0;

    // FPS remains a separate compact field at the far-right end.
    g_fpsLabel->setText(QStringLiteral("%1 / %2 FPS")
        .arg(currentFps, 0, 'f', 0)
        .arg(targetFps, 0, 'f', 0));
    g_fpsLabel->setStyleSheet(kStatusLabelStyle);

    // Dedicated dropped-frame field: count and percentage of total output
    // frames. It stays in the requested position and shows -- when not streaming.
    if (streaming) {
        OBSOutputAutoRelease streamOutput = obs_frontend_get_streaming_output();
        if (streamOutput) {
            const uint64_t droppedFrames = obs_output_get_frames_dropped(streamOutput);
            const uint64_t totalFrames = obs_output_get_total_frames(streamOutput);
            const double droppedPercent = totalFrames > 0
                ? (static_cast<double>(droppedFrames) / static_cast<double>(totalFrames)) * 100.0
                : 0.0;

            g_droppedLabel->setText(QStringLiteral("DROP: %1 (%2%)")
                .arg(static_cast<qulonglong>(droppedFrames))
                .arg(droppedPercent, 0, 'f', 1));

            if (droppedPercent >= 1.0) {
                g_droppedLabel->setStyleSheet(QStringLiteral(
                    "QLabel { color:#FCA5A5; background:transparent; border:0px;"
                    " padding:0px 2px; font-size:9px; font-weight:750; }"));
            } else if (droppedPercent >= 0.1) {
                g_droppedLabel->setStyleSheet(QStringLiteral(
                    "QLabel { color:#FDBA74; background:transparent; border:0px;"
                    " padding:0px 2px; font-size:9px; font-weight:750; }"));
            } else {
                g_droppedLabel->setStyleSheet(QStringLiteral(
                    "QLabel { color:#86EFAC; background:transparent; border:0px;"
                    " padding:0px 2px; font-size:9px; font-weight:750; }"));
            }
        } else {
            g_droppedLabel->setText(QStringLiteral("DROP: --"));
            g_droppedLabel->setStyleSheet(kStatusLabelStyle);
        }
    } else {
        g_droppedLabel->setText(QStringLiteral("DROP: --"));
        g_droppedLabel->setStyleSheet(kStatusLabelStyle);
    }

    g_droppedLabel->setToolTip(QStringLiteral("Dropped frames: count and percentage of total stream frames"));
    const int droppedTextWidth = g_droppedLabel->fontMetrics().horizontalAdvance(g_droppedLabel->text());
    g_droppedLabel->setFixedWidth(droppedTextWidth + 8);

    // Re-evaluate the free menu-bar corner area after OBS/window resizes.
    updateTopBarGeometry();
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

    auto *menuBar = window->menuBar();
    g_menuBar = menuBar;

    // Capture the right edge of OBS' native menu row before adding our corner
    // widget. This remains the stable left boundary of the available right side.
    g_nativeMenuRight = menuBar->contentsRect().left();
    for (QAction *action : menuBar->actions()) {
        const QRect rect = menuBar->actionGeometry(action);
        if (rect.isValid() && !rect.isEmpty())
            g_nativeMenuRight = std::max(g_nativeMenuRight, rect.right() + 1);
    }

    auto *bar = new QWidget(menuBar);
    bar->setObjectName(QStringLiteral("gasbynObsTopBar"));
    bar->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    bar->setStyleSheet(QStringLiteral("QWidget#gasbynObsTopBar { background:transparent; }"));

    auto *layout = new QHBoxLayout(bar);
    layout->setContentsMargins(5, 0, 5, 0);
    layout->setSpacing(4);
    layout->addStretch(1);

    // Keep Virtual Cam as the separate auxiliary control.
    g_virtualCamButton = makeButton(QStringLiteral("◉ Virtual Cam"),
        QStringLiteral("Start or stop the OBS virtual camera"), 90, bar);
    layout->addWidget(g_virtualCamButton);
    addSeparator(layout, bar);

    // Stream and Record buttons take the old LIVE and REC status badge positions.
    g_streamButton = makeButton(QStringLiteral("● Stream"),
        QStringLiteral("Start or stop streaming"), 74, bar);
    g_streamTime = makeStatusLabel(QStringLiteral("00:00:00"), 62, bar);
    g_recordButton = makeButton(QStringLiteral("● Record"),
        QStringLiteral("Start or stop recording"), 78, bar);
    g_recordTime = makeStatusLabel(QStringLiteral("00:00:00"), 62, bar);

    layout->addWidget(g_streamButton);
    layout->addWidget(g_streamTime);
    addSeparator(layout, bar);
    layout->addWidget(g_recordButton);
    layout->addWidget(g_recordTime);
    addSeparator(layout, bar);

    g_droppedLabel = makeStatusLabel(QStringLiteral("DROP: --"), 112, bar);
    g_cpuLabel = makeStatusLabel(QStringLiteral("CPU: --"), 58, bar);
    g_fpsLabel = makeStatusLabel(QStringLiteral("60 / 60 FPS"), 82, bar, Qt::AlignRight);
    layout->addWidget(g_droppedLabel);
    addSeparator(layout, bar);
    layout->addWidget(g_cpuLabel);
    addSeparator(layout, bar);
    layout->addWidget(g_fpsLabel);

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

    // Keep the native OBS menu intact; Qt anchors this compact control group
    // to the far-right corner of the menu bar, immediately after the native menus.
    menuBar->setCornerWidget(bar, Qt::TopRightCorner);
    g_bar = bar;
    bar->show();
    bar->adjustSize();
    bar->setFixedHeight(bar->sizeHint().height());
    menuBar->updateGeometry();
    QTimer::singleShot(0, bar, updateTopBarGeometry);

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

    g_cpuUsage = os_cpu_usage_info_start();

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

    if (g_cpuUsage) {
        os_cpu_usage_info_destroy(g_cpuUsage);
        g_cpuUsage = nullptr;
    }

    g_bar = nullptr;
    g_menuBar = nullptr;
    g_nativeMenuRight = 0;
    g_mainWindow = nullptr;
    g_controlsDock = nullptr;
    g_streamButton = nullptr;
    g_recordButton = nullptr;
    g_virtualCamButton = nullptr;
    g_streamTime = nullptr;
    g_recordTime = nullptr;
    g_droppedLabel = nullptr;
    g_cpuLabel = nullptr;
    g_fpsLabel = nullptr;

    blog(LOG_INFO, "[Gasbyn OBS TopBar] Unloaded");
}
