#include <obs-module.h>
#include <plugin-support.h>
#include <obs-frontend-api.h>
#include <obs.h>
#include <obs.hpp>
#include <util/platform.h>

#include <QApplication>
#include <QByteArray>
#include <QDockWidget>
#include <QElapsedTimer>
#include <QEvent>
#include <QFrame>
#include <QFontDatabase>
#include <QFontMetrics>
#include <QHBoxLayout>
#include <QIcon>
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
constexpr auto kVersion = "1.4.3";

const QString kButtonIdle = QStringLiteral(
    "QPushButton { color:#E2E8F0; background:#242A33; border:1px solid #3B4450;"
    " border-radius:6px; padding:4px 9px; font-size:11px; font-weight:600; }"
    "QPushButton:hover { color:#FFFFFF; background:#303946; border-color:#657386; }"
    "QPushButton:pressed { background:#1A2028; }"
    "QPushButton:disabled { color:#7B8491; background:#20252D; border-color:#343B45; }");

const QString kButtonStreamActive = QStringLiteral(
    "QPushButton { color:#FFFFFF; background:#1769AA; border:1px solid #3387C6;"
    " border-radius:6px; padding:4px 9px; font-size:11px; font-weight:700; }"
    "QPushButton:hover { background:#217DBD; border-color:#68B4E8; }"
    "QPushButton:pressed { background:#10527F; }");

const QString kButtonRecordActive = QStringLiteral(
    "QPushButton { color:#FFFFFF; background:#B8323C; border:1px solid #DE5660;"
    " border-radius:6px; padding:4px 9px; font-size:11px; font-weight:700; }"
    "QPushButton:hover { background:#CF3F49; border-color:#F28B91; }"
    "QPushButton:pressed { background:#922630; }");

const QString kButtonCamActive = QStringLiteral(
    "QPushButton { color:#FFFFFF; background:#6941A5; border:1px solid #8B69C4;"
    " border-radius:6px; padding:4px 9px; font-size:11px; font-weight:700; }"
    "QPushButton:hover { background:#7D55B8; border-color:#B49ADB; }"
    "QPushButton:pressed { background:#543584; }");

const QString kStatusLabelStyle = QStringLiteral(
    "QLabel { color:#D1D8E0; background:transparent; border:0px;"
    " padding:0px 5px; font-size:11px; font-weight:500; }");

QPointer<QMainWindow> g_mainWindow;
QPointer<QWidget> g_bar;
QPointer<QMenuBar> g_menuBar;
QPointer<QDockWidget> g_controlsDock;
QTimer *g_retryTimer = nullptr;
QTimer *g_updateTimer = nullptr;
os_cpu_usage_info_t *g_cpuUsage = nullptr;

QPushButton *g_streamButton = nullptr;
QPushButton *g_recordButton = nullptr;
QPushButton *g_recordPauseButton = nullptr;
QPushButton *g_virtualCamButton = nullptr;
QFrame *g_streamSeparator = nullptr;
QFrame *g_recordSeparator = nullptr;
QFrame *g_dropSeparator = nullptr;
QFrame *g_cpuSeparator = nullptr;
QFrame *g_fpsSeparator = nullptr;
QHBoxLayout *g_barLayout = nullptr;

QLabel *g_streamTime = nullptr;
QLabel *g_recordTime = nullptr;
QLabel *g_droppedLabel = nullptr;
QLabel *g_cpuLabel = nullptr;
QLabel *g_fpsLabel = nullptr;

QElapsedTimer g_streamClock;
QElapsedTimer g_recordClock;
qint64 g_recordElapsedMs = 0;
bool g_wasStreaming = false;
bool g_wasRecording = false;
bool g_wasRecordingPaused = false;
bool g_controlsDockWasVisible = false;

void updateUi();

class MenuResizeFilter final : public QObject {
public:
    explicit MenuResizeFilter(QObject *parent = nullptr) : QObject(parent) {}

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (event->type() == QEvent::Resize && g_bar) {
            QMetaObject::invokeMethod(g_bar, [] { updateUi(); }, Qt::QueuedConnection);
        }
        return QObject::eventFilter(watched, event);
    }
};

void setLabelValue(QLabel *label, const QString &value, const QString &description)
{
    const int available = std::max(0, label->contentsRect().width());
    label->setText(QFontMetrics(label->font()).elidedText(value, Qt::ElideRight, available));
    label->setToolTip(description.isEmpty() ? value : description + QStringLiteral("\n") + value);
}

QString formatElapsed(qint64 elapsedMs, bool active)
{
    if (!active || elapsedMs < 0)
        return QStringLiteral("00:00:00");

    const qint64 seconds = elapsedMs / 1000;
    const qint64 hours = seconds / 3600;
    const qint64 minutes = (seconds % 3600) / 60;
    const qint64 remainingSeconds = seconds % 60;

    return QStringLiteral("%1:%2:%3")
        .arg(hours, 2, 10, QLatin1Char('0'))
        .arg(minutes, 2, 10, QLatin1Char('0'))
        .arg(remainingSeconds, 2, 10, QLatin1Char('0'));
}

qint64 elapsedMs(const QElapsedTimer &clock, bool active)
{
    return active && clock.isValid() ? std::max<qint64>(0, clock.elapsed()) : 0;
}

QPushButton *makeButton(const QString &text, const QString &tooltip,
                        QWidget *parent)
{
    auto *button = new QPushButton(text, parent);
    button->setToolTip(tooltip);
    button->setCursor(Qt::PointingHandCursor);
    button->setFocusPolicy(Qt::NoFocus);
    button->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    button->setFixedHeight(29);
    button->setIconSize(QSize(15, 15));
    button->setStyleSheet(kButtonIdle);
    return button;
}

void setModuleIcon(QPushButton *button, const char *relativePath)
{
    const QByteArray path(relativePath);
    char *resolved = obs_module_file(path.constData());
    if (!resolved)
        return;
    button->setIcon(QIcon(QString::fromUtf8(resolved)));
    bfree(resolved);
}

QLabel *makeStatusLabel(const QString &text, QWidget *parent,
                        Qt::Alignment alignment = Qt::AlignCenter)
{
    auto *label = new QLabel(text, parent);
    label->setAlignment(alignment | Qt::AlignVCenter);
    label->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    label->setFixedHeight(29);
    label->setMinimumWidth(0);
    label->adjustSize();
    label->setStyleSheet(kStatusLabelStyle);
    label->setToolTip(QString());
    return label;
}

void updateUi()
{
    if (!g_bar)
        return;

    const bool streaming = obs_frontend_streaming_active();
    const bool recording = obs_frontend_recording_active();
    const bool recordingPaused = recording && obs_frontend_recording_paused();
    const bool virtualCamActive = obs_frontend_virtualcam_active();

    if (streaming && !g_wasStreaming)
        g_streamClock.start();
    if (!streaming)
        g_streamClock.invalidate();

    if (recording && !g_wasRecording) {
        g_recordElapsedMs = 0;
        g_recordClock.start();
    }
    if (recording && recordingPaused && !g_wasRecordingPaused) {
        g_recordElapsedMs += elapsedMs(g_recordClock, true);
        g_recordClock.invalidate();
    } else if (recording && !recordingPaused && g_wasRecordingPaused) {
        g_recordClock.start();
    }
    if (!recording) {
        g_recordElapsedMs = 0;
        g_recordClock.invalidate();
    }

    g_wasStreaming = streaming;
    g_wasRecording = recording;
    g_wasRecordingPaused = recordingPaused;

    // Stream and Record controls now occupy the former LIVE/REC badge positions.
    // Their button captions and colors show the current state; timers stay adjacent.
    g_streamButton->setText(streaming ? QStringLiteral("LIVE")
                                      : QStringLiteral("Stream"));
    g_streamButton->setToolTip(streaming ? QStringLiteral("Stop streaming")
                                         : QStringLiteral("Start streaming"));
    g_streamButton->setStyleSheet(streaming ? kButtonStreamActive : kButtonIdle);
    setLabelValue(g_streamTime,
        formatElapsed(elapsedMs(g_streamClock, streaming), streaming),
        QStringLiteral("Streaming duration"));

    g_recordButton->setText(recording ? QStringLiteral("REC")
                                      : QStringLiteral("Record"));
    g_recordButton->setToolTip(recording ? QStringLiteral("Stop recording")
                                         : QStringLiteral("Start recording"));
    g_recordButton->setStyleSheet(recording ? kButtonRecordActive : kButtonIdle);
    // Keep this slot reserved while idle so recording start/stop cannot move
    // the rest of the right-anchored toolbar.
    g_recordPauseButton->setEnabled(recording);
    g_recordPauseButton->setText(recordingPaused ? QStringLiteral("Resume")
                                                 : QStringLiteral("Pause"));
    setModuleIcon(g_recordPauseButton, recordingPaused ? "icons/resume.svg" : "icons/pause.svg");
    g_recordPauseButton->setToolTip(recordingPaused ? QStringLiteral("Resume recording")
        : recording ? QStringLiteral("Pause recording") : QStringLiteral("Start recording to enable pause"));
    g_recordPauseButton->setStyleSheet(recordingPaused ? kButtonCamActive : kButtonIdle);
    const qint64 recordElapsed = g_recordElapsedMs +
        (recording && !recordingPaused ? elapsedMs(g_recordClock, true) : 0);
    setLabelValue(g_recordTime, formatElapsed(recordElapsed, recording),
        recordingPaused ? QStringLiteral("Recording is paused")
        : recording ? QStringLiteral("Recording duration") : QStringLiteral("Recording is stopped"));
    g_recordTime->setStyleSheet(recordingPaused
        ? QStringLiteral("QLabel { color:#C3A6F0; background:transparent; border:0px; padding:0px 5px; font-size:11px; font-weight:600; }")
        : kStatusLabelStyle);

    g_virtualCamButton->setText(virtualCamActive ? QStringLiteral("Cam ON")
                                                 : QStringLiteral("Virtual Cam"));
    setModuleIcon(g_virtualCamButton, "icons/camera.svg");
    g_virtualCamButton->setToolTip(virtualCamActive ? QStringLiteral("Stop virtual camera")
                                                    : QStringLiteral("Start virtual camera"));
    g_virtualCamButton->setStyleSheet(virtualCamActive ? kButtonCamActive : kButtonIdle);

    // Query OBS' lightweight CPU sampler once per second, matching its native
    // status bar. No polling thread or per-frame callback is created by the plugin.
    if (g_cpuUsage) {
        const double cpu = os_cpu_usage_info_query(g_cpuUsage);
        setLabelValue(g_cpuLabel, QStringLiteral("CPU: %1%").arg(cpu, 0, 'f', 1),
            QStringLiteral("OBS CPU usage"));
    } else {
        setLabelValue(g_cpuLabel, QStringLiteral("CPU: --"), QStringLiteral("OBS CPU usage"));
    }

    struct obs_video_info videoInfo = {};
    const bool hasVideoInfo = obs_get_video_info(&videoInfo);
    const double currentFps = obs_get_active_fps();
    const double targetFps = (hasVideoInfo && videoInfo.fps_den != 0)
        ? static_cast<double>(videoInfo.fps_num) / static_cast<double>(videoInfo.fps_den)
        : 0.0;

    // FPS remains a separate compact field at the far-right end.
    setLabelValue(g_fpsLabel, QStringLiteral("%1 / %2 FPS")
        .arg(currentFps, 0, 'f', 0)
        .arg(targetFps, 0, 'f', 0), QStringLiteral("Current FPS / configured target FPS"));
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

            setLabelValue(g_droppedLabel, QStringLiteral("DROP: %1 (%2%)")
                .arg(static_cast<qulonglong>(droppedFrames))
                .arg(droppedPercent, 0, 'f', 1), QStringLiteral("Dropped stream frames / total frames"));

            if (droppedPercent >= 1.0) {
                g_droppedLabel->setStyleSheet(QStringLiteral(
                    "QLabel { color:#FCA5A5; background:transparent; border:0px;"
                    " padding:0px 4px; font-size:11px; font-weight:750; }"));
            } else if (droppedPercent >= 0.1) {
                g_droppedLabel->setStyleSheet(QStringLiteral(
                    "QLabel { color:#FDBA74; background:transparent; border:0px;"
                    " padding:0px 4px; font-size:11px; font-weight:750; }"));
            } else {
                g_droppedLabel->setStyleSheet(QStringLiteral(
                    "QLabel { color:#86EFAC; background:transparent; border:0px;"
                    " padding:0px 4px; font-size:11px; font-weight:750; }"));
            }
        } else {
            setLabelValue(g_droppedLabel, QStringLiteral("DROP: --"), QStringLiteral("Stream output is unavailable"));
            g_droppedLabel->setStyleSheet(kStatusLabelStyle);
        }
    } else {
        setLabelValue(g_droppedLabel, QStringLiteral("DROP: --"), QStringLiteral("Dropped frames are available while streaming"));
        g_droppedLabel->setStyleSheet(kStatusLabelStyle);
    }

    // On narrow OBS windows, collapse secondary telemetry before it can
    // overlap the native menu or clip the FPS field at the right edge.
    if (g_menuBar && g_barLayout) {
        int menuRight = 0;
        for (auto *action : g_menuBar->actions()) {
            if (action && action->isVisible())
                menuRight = std::max(menuRight, g_menuBar->actionGeometry(action).right() + 1);
        }
        const int available = std::max(180, g_menuBar->width() - menuRight - 8);
        g_bar->setMaximumWidth(available);
        auto fits = [&] { return g_barLayout->sizeHint().width() <= available; };
        g_virtualCamButton->setVisible(true);
        g_streamTime->setVisible(true);
        g_recordTime->setVisible(true);
        g_droppedLabel->setVisible(true);
        g_cpuLabel->setVisible(true);
        g_recordPauseButton->setText(recordingPaused ? QStringLiteral("Resume") : QStringLiteral("Pause"));
        g_streamSeparator->setVisible(true);
        g_recordSeparator->setVisible(true);
        g_dropSeparator->setVisible(true);
        g_cpuSeparator->setVisible(true);
        g_barLayout->setSpacing(5);
        g_barLayout->setContentsMargins(5, 0, 5, 0);

        if (!fits()) { g_virtualCamButton->hide(); g_streamSeparator->hide(); }
        if (!fits()) { g_cpuLabel->hide(); g_cpuSeparator->hide(); }
        if (!fits()) { g_droppedLabel->hide(); g_dropSeparator->hide(); }
        if (!fits()) g_streamTime->hide();
        if (!fits()) g_recordTime->hide();
        if (!fits()) {
            g_recordPauseButton->setText(QString());
            g_streamButton->setText(streaming ? QStringLiteral("LIVE") : QStringLiteral("Stream"));
            g_recordButton->setText(recording ? QStringLiteral("REC") : QStringLiteral("Record"));
        }
        if (!fits()) g_barLayout->setSpacing(2);
        if (!fits()) {
            g_streamButton->setText(QString());
            g_recordButton->setText(QString());
            g_fpsSeparator->hide();
        } else {
            g_fpsSeparator->show();
        }
    }

    // Recalculate after optional fields have been collapsed.
    g_bar->adjustSize();
    const int stableWidth = std::min(g_bar->sizeHint().width(), g_bar->maximumWidth());
    if (g_bar->width() != stableWidth)
        g_bar->setFixedWidth(stableWidth);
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
    menuBar->installEventFilter(new MenuResizeFilter(menuBar));

    auto *bar = new QWidget(menuBar);
    bar->setObjectName(QStringLiteral("gasbynObsTopBar"));
    bar->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    bar->setStyleSheet(QStringLiteral("QWidget#gasbynObsTopBar { background:transparent; }"));

    auto *layout = new QHBoxLayout(bar);
    g_barLayout = layout;
    layout->setContentsMargins(7, 0, 7, 0);
    layout->setSpacing(7);

    // Keep Virtual Cam as the separate auxiliary control.
    g_virtualCamButton = makeButton(QStringLiteral("Virtual Cam"),
        QStringLiteral("Start or stop the OBS virtual camera"), bar);
    g_virtualCamButton->setFixedWidth(112);
    layout->addWidget(g_virtualCamButton);
    g_streamSeparator = new QFrame(bar);
    g_streamSeparator->setFrameShape(QFrame::VLine);
    g_streamSeparator->setFixedSize(1, 18);
    g_streamSeparator->setStyleSheet(QStringLiteral("QFrame { color:#46505D; background:#46505D; }"));
    layout->addWidget(g_streamSeparator);

    // Stream and Record buttons take the old LIVE and REC status badge positions.
    g_streamButton = makeButton(QStringLiteral("Stream"),
        QStringLiteral("Start or stop streaming"), bar);
    g_streamButton->setFixedWidth(82);
    setModuleIcon(g_streamButton, "icons/stream.svg");
    g_streamTime = makeStatusLabel(QStringLiteral("00:00:00"), bar);
    g_streamTime->setFixedWidth(74);
    g_recordButton = makeButton(QStringLiteral("Record"),
        QStringLiteral("Start or stop recording"), bar);
    g_recordButton->setFixedWidth(84);
    setModuleIcon(g_recordButton, "icons/record.svg");
    g_recordPauseButton = makeButton(QStringLiteral("Pause"),
        QStringLiteral("Pause recording"), bar);
    g_recordPauseButton->setFixedWidth(84);
    setModuleIcon(g_recordPauseButton, "icons/pause.svg");
    g_recordTime = makeStatusLabel(QStringLiteral("00:00:00"), bar);
    g_recordTime->setFixedWidth(74);

    layout->addWidget(g_streamButton);
    layout->addWidget(g_streamTime);
    g_recordSeparator = new QFrame(bar);
    g_recordSeparator->setFrameShape(QFrame::VLine);
    g_recordSeparator->setFixedSize(1, 18);
    g_recordSeparator->setStyleSheet(QStringLiteral("QFrame { color:#46505D; background:#46505D; }"));
    layout->addWidget(g_recordSeparator);
    layout->addWidget(g_recordButton);
    layout->addWidget(g_recordPauseButton);
    layout->addWidget(g_recordTime);
    g_dropSeparator = new QFrame(bar);
    g_dropSeparator->setFrameShape(QFrame::VLine);
    g_dropSeparator->setFixedSize(1, 18);
    g_dropSeparator->setStyleSheet(QStringLiteral("QFrame { color:#46505D; background:#46505D; }"));
    layout->addWidget(g_dropSeparator);

    g_droppedLabel = makeStatusLabel(QStringLiteral("DROP: --"), bar);
    g_cpuLabel = makeStatusLabel(QStringLiteral("CPU: --"), bar);
    g_fpsLabel = makeStatusLabel(QStringLiteral("60 / 60 FPS"), bar, Qt::AlignRight);
    g_droppedLabel->setFixedWidth(100);
    g_cpuLabel->setFixedWidth(68);
    g_fpsLabel->setFixedWidth(86);
    layout->addWidget(g_droppedLabel);
    g_cpuSeparator = new QFrame(bar);
    g_cpuSeparator->setFrameShape(QFrame::VLine);
    g_cpuSeparator->setFixedSize(1, 18);
    g_cpuSeparator->setStyleSheet(QStringLiteral("QFrame { color:#46505D; background:#46505D; }"));
    layout->addWidget(g_cpuSeparator);
    layout->addWidget(g_cpuLabel);
    g_fpsSeparator = new QFrame(bar);
    g_fpsSeparator->setFrameShape(QFrame::VLine);
    g_fpsSeparator->setFixedSize(1, 18);
    g_fpsSeparator->setStyleSheet(QStringLiteral("QFrame { color:#46505D; background:#46505D; }"));
    layout->addWidget(g_fpsSeparator);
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

    QObject::connect(g_recordPauseButton, &QPushButton::clicked, bar, [] {
        if (obs_frontend_recording_active())
            obs_frontend_recording_pause(!obs_frontend_recording_paused());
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
    bar->setFixedSize(bar->sizeHint());
    menuBar->updateGeometry();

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
    g_mainWindow = nullptr;
    g_controlsDock = nullptr;
    g_streamButton = nullptr;
    g_recordButton = nullptr;
    g_recordPauseButton = nullptr;
    g_virtualCamButton = nullptr;
    g_streamTime = nullptr;
    g_recordTime = nullptr;
    g_droppedLabel = nullptr;
    g_cpuLabel = nullptr;
    g_fpsLabel = nullptr;
    g_streamSeparator = nullptr;
    g_recordSeparator = nullptr;
    g_dropSeparator = nullptr;
    g_cpuSeparator = nullptr;
    g_fpsSeparator = nullptr;
    g_barLayout = nullptr;

    blog(LOG_INFO, "[Gasbyn OBS TopBar] Unloaded");
}
