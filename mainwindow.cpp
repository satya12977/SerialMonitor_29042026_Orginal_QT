#include "mainwindow.h"
#include <QSplitter>
#include <QScrollBar>
#include <QHeaderView>
#include <QDateTime>
#include <QApplication>
#include <QScreen>
#include <QInputDialog>
#include <QFileInfo>

// ═══════════════════════════════════════════════════════════
//  CONSTRUCTOR
// ═══════════════════════════════════════════════════════════
MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent),
      m_is26Running(false),
      m_is8Running(false),
      m_isRxCompareRunning(false),
      m_rxLiveRunning(false),
      m_frameCount26(0),
      m_frameCount8(0),
      m_frameCountRxCompare(0),
      m_frameCountRxLive(0),
      m_currentSimLoop(0),
      m_rxCompareCustomCsv(nullptr),
      m_rxCompareCsvStream(nullptr)
{
    m_serial      = new SerialHandler(this);
    m_cmdManager  = new CommandManager(this);
    m_rxCompare   = new RxCompareEngine(this);
    m_simulator   = new Simulator(this);
    m_dataCompare = new DataCompare(this);

    // ✅ FIX: Initialize CSV loggers with prefix parameter
    m_csv26     = new CsvLogger("26BYTES_DATA", this);
    m_csv8      = new CsvLogger("8BYTES_DATA", this);
    m_csvRxLive = new CsvLogger("RXLIVE_DATA", this);

    // ── UI update timer: drains queued frames every 50ms ──
    m_uiUpdateTimer = new QTimer(this);
    m_uiUpdateTimer->setTimerType(Qt::CoarseTimer);
    m_uiUpdateTimer->setInterval(50);

    // ── CSV flush timer: forces disk write every 500ms ────
    m_csvFlushTimer = new QTimer(this);
    m_csvFlushTimer->setTimerType(Qt::CoarseTimer);
    m_csvFlushTimer->setInterval(500);


    m_expectedFilePathSingle.clear();
    m_receivedFilePathSingle.clear();
    m_expectedFilePathMulti.clear();
    m_receivedFilePathsMulti.clear();
    m_isMultiFileRunning = false;
    m_currentMultiFileIndex = 0;

    setupUI();
    setupConnections();

    setWindowTitle("ANVESHA TCRX(BASEBAND) DATA MONITOR");

    QScreen *screen = QApplication::primaryScreen();
    QRect    sg     = screen->availableGeometry();
    int w = sg.width()  * 0.90;
    int h = sg.height() * 0.88;
    resize(w, h);
    move((sg.width() - w) / 2, (sg.height() - h) / 2);

    statusBar()->showMessage("Ready - Select COM port and connect");
}

// ═══════════════════════════════════════════════════════════
//  DESTRUCTOR
// ═══════════════════════════════════════════════════════════
MainWindow::~MainWindow()
{
    m_uiUpdateTimer->stop();
    m_csvFlushTimer->stop();

    stopAll();

    if (m_rxCompareCsvStream) { delete m_rxCompareCsvStream; }
    if (m_rxCompareCustomCsv) { delete m_rxCompareCustomCsv; }

    m_serial->closePort();
}

// ═══════════════════════════════════════════════════════════
//  TEST PREPROCESSING - Implementation
// ═══════════════════════════════════════════════════════════
void MainWindow::testPreprocessing()
{
    qDebug() << "Test preprocessing called - implement as needed";
    statusBar()->showMessage("Test preprocessing executed", 2000);
}

// ═══════════════════════════════════════════════════════════
//  SETUP UI
// ═══════════════════════════════════════════════════════════
void MainWindow::setupUI()
{
    QWidget     *central    = new QWidget(this);
    setCentralWidget(central);
    QVBoxLayout *mainLayout = new QVBoxLayout(central);
    mainLayout->setSpacing(6);
    mainLayout->setContentsMargins(8, 8, 8, 8);

    // ── Connection Panel ───────────────────────────────────
    QGroupBox   *grpConn    = new QGroupBox("Serial Connection");
    QGridLayout *connLayout = new QGridLayout(grpConn);
    connLayout->setSpacing(4);

    connLayout->addWidget(new QLabel("Port:"), 0, 0);
    m_cmbPort = new QComboBox();
    m_cmbPort->setMinimumWidth(180);
    connLayout->addWidget(m_cmbPort, 0, 1);

    m_btnRefresh = new QPushButton("⟳");
    m_btnRefresh->setMaximumWidth(30);
    connLayout->addWidget(m_btnRefresh, 0, 2);

    connLayout->addWidget(new QLabel("Baud:"), 0, 3);
    m_cmbBaud = new QComboBox();
    for (qint32 rate : SerialHandler::supportedBaudRates())
        m_cmbBaud->addItem(QString::number(rate), rate);
    m_cmbBaud->setCurrentIndex(m_cmbBaud->findText("230400"));
    connLayout->addWidget(m_cmbBaud, 0, 4);

    m_btnConnect = new QPushButton("⚡ Connect");
    m_btnConnect->setObjectName("btnConnect");
    connLayout->addWidget(m_btnConnect, 0, 5);

    m_btnDisconnect = new QPushButton("⛔ Disconnect");
    m_btnDisconnect->setObjectName("btnDisconnect");
    m_btnDisconnect->setEnabled(false);
    connLayout->addWidget(m_btnDisconnect, 0, 6);

    m_lblPortStatus = new QLabel("● Disconnected");
    m_lblPortStatus->setObjectName("lblStatus");
    m_lblPortStatus->setStyleSheet("color: #ff6b6b;");
    connLayout->addWidget(m_lblPortStatus, 0, 7);

    // ── GLOBAL Start / Stop ────────────────────────────────
    m_btnGlobalStart = new QPushButton("▶ START ALL");
    m_btnGlobalStart->setObjectName("btnStart");
    m_btnGlobalStart->setMinimumWidth(130);
    m_btnGlobalStart->setEnabled(false);

    m_btnGlobalStop = new QPushButton("■ STOP ALL");
    m_btnGlobalStop->setObjectName("btnStop");
    m_btnGlobalStop->setMinimumWidth(130);
    m_btnGlobalStop->setEnabled(false);

    m_lblGlobalStatus = new QLabel("● All Stopped");
    m_lblGlobalStatus->setObjectName("lblStatus");
    m_lblGlobalStatus->setStyleSheet("color:#ff6b6b;");

    connLayout->addWidget(m_btnGlobalStart,  0, 8);
    connLayout->addWidget(m_btnGlobalStop,   0, 9);
    connLayout->addWidget(m_lblGlobalStatus, 0, 10);
    connLayout->setColumnStretch(10, 1);

    mainLayout->addWidget(grpConn);

    // ── Tab Widget ─────────────────────────────────────────
    m_tabWidget = new QTabWidget();
    m_tabWidget->setDocumentMode(true);
    m_tabWidget->setTabPosition(QTabWidget::North);
    m_tabWidget->setUsesScrollButtons(true);
    m_tabWidget->setElideMode(Qt::ElideNone);
    m_tabWidget->tabBar()->setExpanding(true);
    m_tabWidget->tabBar()->setMinimumWidth(150);
    m_tabWidget->tabBar()->setStyleSheet(
                "QTabBar::tab { min-width: 140px; padding: 8px 12px; } "
                "QTabBar::tab:selected { font-weight: bold; }"
                );

    // ══════════════════════════════════════════════════════
    //  TAB 1 – 26-Byte Monitor
    // ══════════════════════════════════════════════════════
    QWidget     *tab26 = new QWidget();
    QVBoxLayout *lay26 = new QVBoxLayout(tab26);
    lay26->setSpacing(4);
    lay26->setContentsMargins(4, 4, 4, 4);

    QHBoxLayout *ctrl26 = new QHBoxLayout();

    m_lblStatus26 = new QLabel("Status: Idle | Frames: 0");
    m_lblStatus26->setObjectName("lblStatus");
    m_lblStatus26->setStyleSheet("font-weight:bold; color:#888;");

    m_btnClear26 = new QPushButton("🗑 Clear");
    m_btnSave26  = new QPushButton("💾 Save Log");

    m_switchRepeat26 = new ToggleSwitch("Repetition");
    m_switchRepeat26->setChecked(true);
    m_switchRepeat26->setToolTip(
                "ON  = log every frame received\n"
                "OFF = log each unique frame only once");

    ctrl26->addWidget(m_btnClear26);
    ctrl26->addWidget(m_btnSave26);
    ctrl26->addWidget(m_switchRepeat26);

    ctrl26->addStretch();
    ctrl26->addWidget(m_lblStatus26);
    lay26->addLayout(ctrl26);

    m_table26 = new QTableWidget(0, 3);
    m_table26->setHorizontalHeaderLabels({"DateTime", "Frame (26 Bytes)", "Status"});
    m_table26->horizontalHeader()->setStretchLastSection(true);
    m_table26->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_table26->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_table26->setAlternatingRowColors(true);
    m_table26->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table26->verticalHeader()->setDefaultSectionSize(30);
    m_table26->verticalHeader()->setSectionResizeMode(QHeaderView::Fixed);
    m_table26->setSortingEnabled(false);
    lay26->addWidget(m_table26);
    m_tabWidget->addTab(tab26, "📦 26-Byte Monitor");

    // ══════════════════════════════════════════════════════
    //  TAB 2 – 8-Byte Monitor
    // ══════════════════════════════════════════════════════
    QWidget     *tab8 = new QWidget();
    QVBoxLayout *lay8 = new QVBoxLayout(tab8);
    lay8->setSpacing(4);
    lay8->setContentsMargins(4, 4, 4, 4);

    QHBoxLayout *ctrl8 = new QHBoxLayout();
    m_lblStatus8 = new QLabel("Status: Idle | Frames: 0");
    m_lblStatus8->setObjectName("lblStatus");
    m_lblStatus8->setStyleSheet("font-weight:bold; color:#888;");
    m_btnClear8 = new QPushButton("🗑 Clear");
    m_btnSave8  = new QPushButton("💾 Save Log");

    m_switchRepeat8 = new ToggleSwitch("Repetition");
    m_switchRepeat8->setChecked(true);
    m_switchRepeat8->setToolTip(
                "ON  = log every frame received\n"
                "OFF = log each unique 8-byte command only once");

    ctrl8->addWidget(m_btnClear8);
    ctrl8->addWidget(m_btnSave8);
    ctrl8->addWidget(m_switchRepeat8);

    ctrl8->addStretch();
    ctrl8->addWidget(m_lblStatus8);
    lay8->addLayout(ctrl8);

    m_table8 = new QTableWidget(0, 4);
    m_table8->setHorizontalHeaderLabels(
    {"DateTime", "Extracted (8 Bytes)", "Full Frame (26 Bytes)", "Status"});
    m_table8->horizontalHeader()->setStretchLastSection(true);
    m_table8->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_table8->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Interactive);
    m_table8->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
    m_table8->setAlternatingRowColors(true);
    m_table8->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table8->verticalHeader()->setDefaultSectionSize(30);
    m_table8->verticalHeader()->setSectionResizeMode(QHeaderView::Fixed);
    m_table8->setSortingEnabled(false);
    m_table8->setColumnWidth(1, 180);
    lay8->addWidget(m_table8);
    m_tabWidget->addTab(tab8, "📋 8-Byte Monitor");

    // ══════════════════════════════════════════════════════
    //  TAB 3 – RxCompare + Commands
    // ══════════════════════════════════════════════════════
    QWidget     *tabRx  = new QWidget();
    QVBoxLayout *layRx  = new QVBoxLayout(tabRx);
    layRx->setSpacing(4);
    layRx->setContentsMargins(4, 4, 4, 4);

    m_rxCompareSplitter = new QSplitter(Qt::Horizontal);

    // LEFT – command list
    QWidget     *rxLeft  = new QWidget();
    QVBoxLayout *rxLeftL = new QVBoxLayout(rxLeft);
    rxLeftL->setContentsMargins(0, 0, 0, 0);
    rxLeftL->setSpacing(6);

    QGroupBox   *grpCmds  = new QGroupBox("Expected Commands");
    grpCmds->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Expanding);
    QVBoxLayout *cmdLayout = new QVBoxLayout(grpCmds);

    m_tableCommands = new QTableWidget(0, 3);
    m_tableCommands->setHorizontalHeaderLabels({"#", "8-Byte Command", "26-Byte Frame"});
    m_tableCommands->horizontalHeader()->setStretchLastSection(true);
    m_tableCommands->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_tableCommands->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Interactive);
    m_tableCommands->setAlternatingRowColors(true);
    m_tableCommands->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_tableCommands->verticalHeader()->setDefaultSectionSize(30);
    m_tableCommands->verticalHeader()->setSectionResizeMode(QHeaderView::Fixed);
    m_tableCommands->setSortingEnabled(false);
    m_tableCommands->setColumnWidth(1, 180);
    m_tableCommands->setMinimumHeight(200);
    m_tableCommands->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    cmdLayout->addWidget(m_tableCommands);

    QHBoxLayout *cmdBtnL = new QHBoxLayout();
    m_btnLoadFile  = new QPushButton("📂 Load");
    m_btnAddCmd    = new QPushButton("➕ Add");
    m_btnRemoveCmd = new QPushButton("➖ Remove");
    m_btnClearCmds = new QPushButton("🗑 Clear");
    m_btnSaveCmds  = new QPushButton("💾 Save");
    cmdBtnL->addWidget(m_btnLoadFile);
    cmdBtnL->addWidget(m_btnAddCmd);
    cmdBtnL->addWidget(m_btnRemoveCmd);
    cmdBtnL->addWidget(m_btnClearCmds);
    cmdBtnL->addWidget(m_btnSaveCmds);
    cmdLayout->addLayout(cmdBtnL);
    rxLeftL->addWidget(grpCmds, 1);

    QGroupBox   *grpGen  = new QGroupBox("Generate");
    grpGen->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    QHBoxLayout *genL    = new QHBoxLayout(grpGen);
    genL->setSpacing(4);
    genL->addWidget(new QLabel("Count:"));
    m_spnGenCount = new QSpinBox();
    m_spnGenCount->setRange(1, 10000);
    m_spnGenCount->setValue(64);
    genL->addWidget(m_spnGenCount);
    m_btnGenCmds = new QPushButton("⚡ Generate");
    genL->addWidget(m_btnGenCmds);
    genL->addStretch();
    rxLeftL->addWidget(grpGen, 0);

    QGroupBox   *grpGenFile = new QGroupBox("Generate to File");
    grpGenFile->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    QHBoxLayout *genFileL   = new QHBoxLayout(grpGenFile);
    genFileL->setSpacing(4);
    genFileL->addWidget(new QLabel("Count:"));
    m_spnGenFileCount = new QSpinBox();
    m_spnGenFileCount->setRange(1, 10000);
    m_spnGenFileCount->setValue(320);
    genFileL->addWidget(m_spnGenFileCount);
    m_btnGenToFile = new QPushButton("📝 Gen & Save");
    genFileL->addWidget(m_btnGenToFile);
    genFileL->addStretch();
    rxLeftL->addWidget(grpGenFile, 0);

    // RIGHT – compare results
    QWidget     *rxRight  = new QWidget();
    QVBoxLayout *rxRightL = new QVBoxLayout(rxRight);
    rxRightL->setContentsMargins(0, 0, 0, 0);

    QGroupBox   *grpCtrl = new QGroupBox("RxCompare Controls");
    QHBoxLayout *ctrlL   = new QHBoxLayout(grpCtrl);
    ctrlL->addWidget(new QLabel("Min Rep:"));
    m_spnMinRep = new QSpinBox();
    m_spnMinRep->setRange(1, 100);
    m_spnMinRep->setValue(1);
    ctrlL->addWidget(m_spnMinRep);
    ctrlL->addWidget(new QLabel("Max Rep:"));
    m_spnMaxRep = new QSpinBox();
    m_spnMaxRep->setRange(1, 100);
    m_spnMaxRep->setValue(32);
    ctrlL->addWidget(m_spnMaxRep);
    ctrlL->addStretch();
    m_btnClearCompare = new QPushButton("🗑 Clear");
    m_btnSaveCompare  = new QPushButton("💾 Save Log");
    ctrlL->addWidget(m_btnClearCompare);
    ctrlL->addWidget(m_btnSaveCompare);
    rxRightL->addWidget(grpCtrl);

    m_lblCompareResult = new QLabel("RxCompare: Idle");
    m_lblCompareResult->setObjectName("lblResult");
    m_lblCompareResult->setAlignment(Qt::AlignCenter);
    rxRightL->addWidget(m_lblCompareResult);

    m_tableCompare = new QTableWidget(0, 5);
    m_tableCompare->setHorizontalHeaderLabels(
    {"DateTime", "Loop", "Received", "Issues", "Status"});
    m_tableCompare->horizontalHeader()->setStretchLastSection(true);
    m_tableCompare->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_tableCompare->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    m_tableCompare->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    m_tableCompare->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Stretch);
    m_tableCompare->setAlternatingRowColors(true);
    m_tableCompare->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_tableCompare->verticalHeader()->setDefaultSectionSize(30);
    m_tableCompare->verticalHeader()->setSectionResizeMode(QHeaderView::Fixed);
    m_tableCompare->setSortingEnabled(false);
    rxRightL->addWidget(m_tableCompare);

    m_rxCompareSplitter->addWidget(rxLeft);
    m_rxCompareSplitter->addWidget(rxRight);
    m_rxCompareSplitter->setStretchFactor(0, 1);
    m_rxCompareSplitter->setStretchFactor(1, 2);
    layRx->addWidget(m_rxCompareSplitter);
    m_tabWidget->addTab(tabRx, "🔍 RxCompare + Commands");

    // ══════════════════════════════════════════════════════
    //  TAB 4 – RX Data Live
    // ══════════════════════════════════════════════════════
    QWidget     *tabLive = new QWidget();
    QVBoxLayout *layLive = new QVBoxLayout(tabLive);
    layLive->setSpacing(4);
    layLive->setContentsMargins(4, 4, 4, 4);

    QHBoxLayout *liveCtrl = new QHBoxLayout();
    m_btnClearRxLive   = new QPushButton("🗑 Clear");
    m_btnSaveRxLiveLog = new QPushButton("💾 Save Log");
    liveCtrl->addWidget(m_btnClearRxLive);
    liveCtrl->addWidget(m_btnSaveRxLiveLog);
    liveCtrl->addStretch();
    m_lblRxLiveStatus = new QLabel("Status: Idle");
    m_lblRxLiveStatus->setObjectName("lblStatus");
    m_lblRxLiveStatus->setStyleSheet("font-weight:bold; color:#888;");
    m_lblRxLiveCount = new QLabel("Frames: 0");
    m_lblRxLiveCount->setObjectName("lblStatus");
    liveCtrl->addWidget(m_lblRxLiveStatus);
    liveCtrl->addWidget(m_lblRxLiveCount);
    layLive->addLayout(liveCtrl);

    m_rxLiveTextDisplay = new QPlainTextEdit();
    m_rxLiveTextDisplay->setReadOnly(true);
    m_rxLiveTextDisplay->setLineWrapMode(QPlainTextEdit::NoWrap);

    QFont monoFont("Courier New", 12);
    monoFont.setStyleHint(QFont::Monospace);
    m_rxLiveTextDisplay->setFont(monoFont);
    m_rxLiveTextDisplay->setStyleSheet(
                "QPlainTextEdit {"
                "  background-color: #1a1a2e;"
                "  color: #e0e0e0;"
                "  border: 1px solid #444;"
                "  selection-background-color: #264f78;"
                "}");

    // ✅ FIX: Set reasonable memory limit instead of unlimited
    m_rxLiveTextDisplay->setMaximumBlockCount(1000);

    layLive->addWidget(m_rxLiveTextDisplay);
    m_tabWidget->addTab(tabLive, "📡 RX Data Live");

    // ══════════════════════════════════════════════════════
    //  TAB 5 – Simulator
    // ══════════════════════════════════════════════════════
    QWidget     *tabSim     = new QWidget();
    QVBoxLayout *laySimMain = new QVBoxLayout(tabSim);
    laySimMain->setSpacing(4);
    laySimMain->setContentsMargins(4, 4, 4, 4);

    QSplitter *simSplitter = new QSplitter(Qt::Horizontal);

    QWidget     *simLeft  = new QWidget();
    QVBoxLayout *simLeftL = new QVBoxLayout(simLeft);
    simLeftL->setContentsMargins(0, 0, 0, 0);

    QGroupBox   *grpSimCmds = new QGroupBox("Simulator Commands");
    QVBoxLayout *simCmdL    = new QVBoxLayout(grpSimCmds);

    m_tableSimCommands = new QTableWidget(0, 3);
    m_tableSimCommands->setHorizontalHeaderLabels({"#", "8-Byte Command", "26-Byte Frame"});
    m_tableSimCommands->horizontalHeader()->setStretchLastSection(true);
    m_tableSimCommands->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_tableSimCommands->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Interactive);
    m_tableSimCommands->setAlternatingRowColors(true);
    m_tableSimCommands->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_tableSimCommands->verticalHeader()->setDefaultSectionSize(30);
    m_tableSimCommands->verticalHeader()->setSectionResizeMode(QHeaderView::Fixed);
    m_tableSimCommands->setSortingEnabled(false);
    m_tableSimCommands->setColumnWidth(1, 180);
    m_tableSimCommands->setMaximumHeight(250);
    simCmdL->addWidget(m_tableSimCommands);

    QHBoxLayout *simCmdBtnL = new QHBoxLayout();
    m_btnSimLoadFile  = new QPushButton("📂 Load");
    m_btnSimAddCmd    = new QPushButton("➕ Add");
    m_btnSimRemoveCmd = new QPushButton("➖ Remove");
    m_btnSimClearCmds = new QPushButton("🗑 Clear");
    simCmdBtnL->addWidget(m_btnSimLoadFile);
    simCmdBtnL->addWidget(m_btnSimAddCmd);
    simCmdBtnL->addWidget(m_btnSimRemoveCmd);
    simCmdBtnL->addWidget(m_btnSimClearCmds);
    simCmdL->addLayout(simCmdBtnL);

    QGroupBox   *grpSimGen = new QGroupBox("Generate");
    QHBoxLayout *simGenL   = new QHBoxLayout(grpSimGen);
    simGenL->addWidget(new QLabel("Count:"));
    m_spnSimGenCount = new QSpinBox();
    m_spnSimGenCount->setRange(1, 10000);
    m_spnSimGenCount->setValue(320);
    simGenL->addWidget(m_spnSimGenCount);
    m_btnSimGenerate = new QPushButton("⚡ Generate");
    simGenL->addWidget(m_btnSimGenerate);
    simCmdL->addWidget(grpSimGen);

    QGroupBox   *grpSimSave = new QGroupBox("Save to File");
    QHBoxLayout *simSaveL   = new QHBoxLayout(grpSimSave);
    m_btnSimSave8Byte  = new QPushButton("💾 8-Byte");
    m_btnSimSave26Byte = new QPushButton("💾 26-Byte");
    simSaveL->addWidget(m_btnSimSave8Byte);
    simSaveL->addWidget(m_btnSimSave26Byte);
    simCmdL->addWidget(grpSimSave);

    simLeftL->addWidget(grpSimCmds);
    simLeftL->addStretch();

    QWidget     *simRight  = new QWidget();
    QVBoxLayout *simRightL = new QVBoxLayout(simRight);
    simRightL->setContentsMargins(0, 0, 0, 0);

    QGroupBox   *grpSimCtrl = new QGroupBox("Simulator Controls");
    QGridLayout *simCtrlL   = new QGridLayout(grpSimCtrl);
    simCtrlL->addWidget(new QLabel("Loops:"), 0, 0);
    m_spnSimLoops = new QSpinBox();
    m_spnSimLoops->setRange(1, 100000);
    m_spnSimLoops->setValue(1);
    simCtrlL->addWidget(m_spnSimLoops, 0, 1);
    simCtrlL->addWidget(new QLabel("Reps/Cmd:"), 0, 2);
    m_spnSimReps = new QSpinBox();
    m_spnSimReps->setRange(1, 100);
    m_spnSimReps->setValue(8);
    simCtrlL->addWidget(m_spnSimReps, 0, 3);
    m_chkSimForever = new QCheckBox("Loop Forever");
    simCtrlL->addWidget(m_chkSimForever, 1, 0, 1, 2);
    m_btnSimStart = new QPushButton("▶ Start");
    m_btnSimStart->setObjectName("btnStart");
    m_btnSimStop  = new QPushButton("■ Stop");
    m_btnSimStop->setObjectName("btnStop");
    m_btnSimStop->setEnabled(false);
    simCtrlL->addWidget(m_btnSimStart, 1, 2);
    simCtrlL->addWidget(m_btnSimStop,  1, 3);
    simRightL->addWidget(grpSimCtrl);

    m_lblSimStatus = new QLabel("Simulator: Idle");
    m_lblSimStatus->setObjectName("lblStatus");
    simRightL->addWidget(m_lblSimStatus);

    QHBoxLayout *simLoopInfoL = new QHBoxLayout();
    m_lblSimCurrentLoop = new QLabel("Sending: --");
    m_lblSimCurrentLoop->setObjectName("lblResult");
    m_lblSimCurrentLoop->setAlignment(Qt::AlignCenter);
    simLoopInfoL->addWidget(m_lblSimCurrentLoop);
    m_lblSimLoopTime = new QLabel("Loop Time: --");
    m_lblSimLoopTime->setObjectName("lblResult");
    m_lblSimLoopTime->setAlignment(Qt::AlignCenter);
    simLoopInfoL->addWidget(m_lblSimLoopTime);
    simRightL->addLayout(simLoopInfoL);

    m_progressSim = new QProgressBar();
    simRightL->addWidget(m_progressSim);

    m_tableSimLog = new QTableWidget(0, 6);
    m_tableSimLog->setHorizontalHeaderLabels(
    {"DateTime", "Loop", "Cmd#", "Rep", "Frame (26 Bytes)", "Status"});
    m_tableSimLog->horizontalHeader()->setStretchLastSection(true);
    m_tableSimLog->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_tableSimLog->setAlternatingRowColors(true);
    m_tableSimLog->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_tableSimLog->verticalHeader()->setDefaultSectionSize(30);
    m_tableSimLog->verticalHeader()->setSectionResizeMode(QHeaderView::Fixed);
    m_tableSimLog->setSortingEnabled(false);
    simRightL->addWidget(m_tableSimLog);

    simSplitter->addWidget(simLeft);
    simSplitter->addWidget(simRight);
    simSplitter->setStretchFactor(0, 1);
    simSplitter->setStretchFactor(1, 2);
    laySimMain->addWidget(simSplitter);
    m_tabWidget->addTab(tabSim, "🚀 Simulator");

    // ══════════════════════════════════════════════════════
    //  TAB 6 – Enhanced Offline Compare (Single + Multiple)
    // ══════════════════════════════════════════════════════
    QWidget     *tabOfflineCompare = new QWidget();
    QVBoxLayout *layOfflineCompare = new QVBoxLayout(tabOfflineCompare);
    layOfflineCompare->setSpacing(4);
    layOfflineCompare->setContentsMargins(4, 4, 4, 4);

    // Sub-tab widget for Single vs Multiple compare modes
    m_offlineCompareTabWidget = new QTabWidget();
    m_offlineCompareTabWidget->setTabPosition(QTabWidget::North);

    // ────────────────────────────────────────────────────
    //  SINGLE FILE COMPARE TAB
    // ────────────────────────────────────────────────────
    m_singleCompareWidget = new QWidget();
    QVBoxLayout *singleLayout = new QVBoxLayout(m_singleCompareWidget);
    singleLayout->setSpacing(6);

    // File selection for single compare
    QGroupBox   *grpSingleFiles = new QGroupBox("File Selection - Single Compare");
    QGridLayout *singleFilesLayout = new QGridLayout(grpSingleFiles);

    singleFilesLayout->addWidget(new QLabel("Expected Commands:"), 0, 0);
    m_lblExpectedFileSingle = new QLabel("No file loaded");
    m_lblExpectedFileSingle->setStyleSheet("color:#888; padding:4px; border:1px solid #ccc;");
    singleFilesLayout->addWidget(m_lblExpectedFileSingle, 0, 1);
    m_btnLoadExpectedSingle = new QPushButton("📂 Browse");
    singleFilesLayout->addWidget(m_btnLoadExpectedSingle, 0, 2);

    singleFilesLayout->addWidget(new QLabel("Received Data:"), 1, 0);
    m_lblReceivedFileSingle = new QLabel("No file loaded");
    m_lblReceivedFileSingle->setStyleSheet("color:#888; padding:4px; border:1px solid #ccc;");
    singleFilesLayout->addWidget(m_lblReceivedFileSingle, 1, 1);
    m_btnLoadReceivedSingle = new QPushButton("📂 Browse");
    singleFilesLayout->addWidget(m_btnLoadReceivedSingle, 1, 2);

    singleLayout->addWidget(grpSingleFiles);

    // Single compare controls
    QHBoxLayout *singleCtrlLayout = new QHBoxLayout();
    m_btnStartSingleCompare = new QPushButton("🔍 Start Single Compare");
    m_btnStartSingleCompare->setObjectName("btnStart");
    m_btnStartSingleCompare->setEnabled(false);
    singleCtrlLayout->addWidget(m_btnStartSingleCompare);
    singleCtrlLayout->addStretch();
    singleLayout->addLayout(singleCtrlLayout);

    // Single compare progress
    m_progressSingleCompare = new QProgressBar();
    singleLayout->addWidget(m_progressSingleCompare);

    // Single compare results
    m_tableSingleResults = new QTableWidget(0, 7);
    // Single compare results - clearer headers
    m_tableSingleResults = new QTableWidget(0, 6);
    m_tableSingleResults->setHorizontalHeaderLabels({
        "Loop #", "Matched", "Expected", "Missed", "Details", "Status"
    });
    m_tableSingleResults->horizontalHeader()->setStretchLastSection(true);
    m_tableSingleResults->setAlternatingRowColors(true);
    singleLayout->addWidget(m_tableSingleResults);

    m_offlineCompareTabWidget->addTab(m_singleCompareWidget, "📄 Single File");

    // ────────────────────────────────────────────────────
    //  MULTIPLE FILE COMPARE TAB
    // ────────────────────────────────────────────────────
    m_multiCompareWidget = new QWidget();
    QVBoxLayout *multiLayout = new QVBoxLayout(m_multiCompareWidget);
    multiLayout->setSpacing(6);

    // Expected file for multi compare
    QGroupBox   *grpMultiExpected = new QGroupBox("Expected Commands File");
    QHBoxLayout *multiExpectedLayout = new QHBoxLayout(grpMultiExpected);
    m_lblExpectedFileMulti = new QLabel("No file loaded");
    m_lblExpectedFileMulti->setStyleSheet("color:#888; padding:4px; border:1px solid #ccc;");
    multiExpectedLayout->addWidget(m_lblExpectedFileMulti);
    m_btnLoadExpectedMulti = new QPushButton("📂 Browse");
    multiExpectedLayout->addWidget(m_btnLoadExpectedMulti);
    multiLayout->addWidget(grpMultiExpected);

    // Multiple received files management
    QGroupBox   *grpMultiReceived = new QGroupBox("Received Data Files");
    QVBoxLayout *multiReceivedLayout = new QVBoxLayout(grpMultiReceived);

    QHBoxLayout *multiFileButtons = new QHBoxLayout();
    m_btnAddReceivedFile = new QPushButton("➕ Add Files");
    m_btnRemoveReceivedFile = new QPushButton("➖ Remove Selected");
    m_btnClearReceivedFiles = new QPushButton("🗑 Clear All");
    multiFileButtons->addWidget(m_btnAddReceivedFile);
    multiFileButtons->addWidget(m_btnRemoveReceivedFile);
    multiFileButtons->addWidget(m_btnClearReceivedFiles);
    multiFileButtons->addStretch();
    multiReceivedLayout->addLayout(multiFileButtons);

    m_listReceivedFiles = new QListWidget();
    m_listReceivedFiles->setMinimumHeight(120);
    m_listReceivedFiles->setStyleSheet(
        "QListWidget { border: 1px solid #ccc; }"
        "QListWidget::item { padding: 4px; }"
        "QListWidget::item:selected { background: #3498db; color: white; }"
    );
    multiReceivedLayout->addWidget(m_listReceivedFiles);

    multiLayout->addWidget(grpMultiReceived);

    // Multiple compare controls
    QHBoxLayout *multiCtrlLayout = new QHBoxLayout();
    m_btnStartMultiCompare = new QPushButton("🔍 Start Multi Compare");
    m_btnStartMultiCompare->setObjectName("btnStart");
    m_btnStartMultiCompare->setEnabled(false);
    multiCtrlLayout->addWidget(m_btnStartMultiCompare);
    multiCtrlLayout->addStretch();
    multiLayout->addLayout(multiCtrlLayout);

    // Multiple compare progress
    m_progressMultiCompare = new QProgressBar();
    multiLayout->addWidget(m_progressMultiCompare);

    // Multiple compare results (with file column)
    m_tableMultiResults = new QTableWidget(0, 8);
    // Multiple compare results - clearer headers
    m_tableMultiResults = new QTableWidget(0, 7);
    m_tableMultiResults->setHorizontalHeaderLabels({
        "File", "Loop #", "Matched", "Expected", "Missed", "Details", "Status"
    });
    m_tableMultiResults->horizontalHeader()->setStretchLastSection(true);
    m_tableMultiResults->setAlternatingRowColors(true);
    multiLayout->addWidget(m_tableMultiResults);

    m_offlineCompareTabWidget->addTab(m_multiCompareWidget, "📁 Multiple Files");

    // ────────────────────────────────────────────────────
    //  COMMON CONTROLS (bottom of main tab)
    // ────────────────────────────────────────────────────
    layOfflineCompare->addWidget(m_offlineCompareTabWidget);

    QHBoxLayout *commonCtrlLayout = new QHBoxLayout();
    m_btnCancelAnyCompare = new QPushButton("⛔ Cancel");
    m_btnCancelAnyCompare->setObjectName("btnStop");
    m_btnCancelAnyCompare->setEnabled(false);
    m_btnSaveAnyCompareLog = new QPushButton("💾 Save Results");
    m_btnSaveAnyCompareLog->setEnabled(false);

    commonCtrlLayout->addWidget(m_btnCancelAnyCompare);
    commonCtrlLayout->addWidget(m_btnSaveAnyCompareLog);
    commonCtrlLayout->addStretch();

    m_lblCompareStatus = new QLabel("Select compare mode and load files to begin");
    m_lblCompareStatus->setObjectName("lblStatus");
    commonCtrlLayout->addWidget(m_lblCompareStatus);

    layOfflineCompare->addLayout(commonCtrlLayout);

    m_tabWidget->addTab(tabOfflineCompare, "📊 Offline Compare");

    // ══════════════════════════════════════════════════════
    //  TAB 7 – Frame Counter
    // ══════════════════════════════════════════════════════
    QWidget     *tabFrameCounter = new QWidget();
    QVBoxLayout *layFrameCounter = new QVBoxLayout(tabFrameCounter);
    layFrameCounter->setSpacing(4);
    layFrameCounter->setContentsMargins(4, 4, 4, 4);

    QGroupBox   *grpFrameCounterFile = new QGroupBox("Load Received Data File");
    QHBoxLayout *frameCounterFileL   = new QHBoxLayout(grpFrameCounterFile);
    frameCounterFileL->addWidget(new QLabel("File:"));
    m_lblFrameCounterFile = new QLabel("No file loaded");
    m_lblFrameCounterFile->setStyleSheet("color:#888; padding:4px; border:1px solid #ccc;");
    frameCounterFileL->addWidget(m_lblFrameCounterFile);
    m_btnLoadFrameCounterFile = new QPushButton("📂 Load");
    frameCounterFileL->addWidget(m_btnLoadFrameCounterFile);
    layFrameCounter->addWidget(grpFrameCounterFile);

    QHBoxLayout *frameCounterCtrl = new QHBoxLayout();
    m_btnStartFrameCounter = new QPushButton("▶ Start");
    m_btnStartFrameCounter->setObjectName("btnStart");
    m_btnStartFrameCounter->setEnabled(false);
    m_btnStopFrameCounter = new QPushButton("■ Stop");
    m_btnStopFrameCounter->setObjectName("btnStop");
    m_btnStopFrameCounter->setEnabled(false);
    m_btnSaveFrameCounterLog = new QPushButton("💾 Save Log");
    m_btnSaveFrameCounterLog->setEnabled(false);
    frameCounterCtrl->addWidget(m_btnStartFrameCounter);
    frameCounterCtrl->addWidget(m_btnStopFrameCounter);
    frameCounterCtrl->addWidget(m_btnSaveFrameCounterLog);
    frameCounterCtrl->addStretch();
    layFrameCounter->addLayout(frameCounterCtrl);

    m_progressFrameCounter = new QProgressBar();
    layFrameCounter->addWidget(m_progressFrameCounter);

    m_tableFrameCounterResults = new QTableWidget(0, 4);
    m_tableFrameCounterResults->setHorizontalHeaderLabels({
        "Frame #", "Counter Value", "Difference", "Status"
    });
    m_tableFrameCounterResults->horizontalHeader()->setStretchLastSection(true);
    m_tableFrameCounterResults->setAlternatingRowColors(true);
    layFrameCounter->addWidget(m_tableFrameCounterResults);

    m_tabWidget->addTab(tabFrameCounter, "📊 Frame Counter");

    mainLayout->addWidget(m_tabWidget, 1);

    onRefreshPorts();
}

// ═══════════════════════════════════════════════════════════
//  SETUP CONNECTIONS
// ═══════════════════════════════════════════════════════════
void MainWindow::setupConnections()
{
    // Serial
    connect(m_btnConnect,    &QPushButton::clicked, this, &MainWindow::onConnectClicked);
    connect(m_btnDisconnect, &QPushButton::clicked, this, &MainWindow::onDisconnectClicked);
    connect(m_btnRefresh,    &QPushButton::clicked, this, &MainWindow::onRefreshPorts);

    connect(m_serial, &SerialHandler::portOpened,
            this, [this]() { updatePortStatus(true); });
    connect(m_serial, &SerialHandler::portClosed,
            this, [this]() { updatePortStatus(false); });
    connect(m_serial, &SerialHandler::errorOccurred,
            this, [this](const QString &e) {
        statusBar()->showMessage("Error: " + e, 5000);
    });

    // Frames arrive from serial thread → queue only, no GUI ops
    connect(m_serial, &SerialHandler::frameReceived,
            this, &MainWindow::onFrameReceived,
            Qt::DirectConnection);

    // Global start/stop
    connect(m_btnGlobalStart, &QPushButton::clicked, this, &MainWindow::onGlobalStart);
    connect(m_btnGlobalStop,  &QPushButton::clicked, this, &MainWindow::onGlobalStop);

    // UI update timer
    connect(m_uiUpdateTimer, &QTimer::timeout, this, &MainWindow::onUpdateTimer);

    // CSV flush timer
    connect(m_csvFlushTimer, &QTimer::timeout, this, [this]()
    {
        if (m_is26Running)   m_csv26->flush();
        if (m_is8Running)    m_csv8->flush();
        if (m_rxLiveRunning) m_csvRxLive->flush();
        if (m_isRxCompareRunning && m_rxCompareCsvStream)
            m_rxCompareCsvStream->flush();
    });

    // Tab switch
    connect(m_tabWidget, &QTabWidget::currentChanged, this, &MainWindow::onTabChanged);

    // Tab 1 clear/save
    connect(m_btnClear26, &QPushButton::clicked, this, &MainWindow::onClear26Monitor);
    connect(m_btnSave26,  &QPushButton::clicked, this, &MainWindow::onSave26Log);

    // Tab 2 clear/save
    connect(m_btnClear8, &QPushButton::clicked, this, &MainWindow::onClear8Monitor);
    connect(m_btnSave8,  &QPushButton::clicked, this, &MainWindow::onSave8Log);

    // Tab 3 commands
    connect(m_btnLoadFile,  &QPushButton::clicked, this, &MainWindow::onLoadCommandsFromFile);
    connect(m_btnAddCmd,    &QPushButton::clicked, this, &MainWindow::onAddCommand);
    connect(m_btnRemoveCmd, &QPushButton::clicked, this, &MainWindow::onRemoveCommand);
    connect(m_btnClearCmds, &QPushButton::clicked, this, &MainWindow::onClearCommands);
    connect(m_btnSaveCmds,  &QPushButton::clicked, this, &MainWindow::onSaveCommandsToFile);
    connect(m_btnGenCmds,   &QPushButton::clicked, this, &MainWindow::onGenerateCommands);
    connect(m_btnGenToFile, &QPushButton::clicked, this, &MainWindow::onGenerateToFile);

    connect(m_cmdManager, &CommandManager::commandsChanged, this, [this]() {
        m_tableCommands->setRowCount(0);
        for (int i = 0; i < m_cmdManager->commandCount(); ++i) {
            QByteArray cmd   = m_cmdManager->commandAt(i);
            QByteArray frame = CommandManager::buildFrame(cmd);
            int row = m_tableCommands->rowCount();
            m_tableCommands->insertRow(row);
            m_tableCommands->setItem(row, 0, new QTableWidgetItem(QString::number(i + 1)));
            m_tableCommands->setItem(row, 1, new QTableWidgetItem(CommandManager::toHexString(cmd)));
            m_tableCommands->setItem(row, 2, new QTableWidgetItem(CommandManager::toHexString(frame)));
        }
        statusBar()->showMessage(
                    QString("Commands loaded: %1").arg(m_cmdManager->commandCount()), 3000);
    });

    // Tab 3 compare clear/save
    connect(m_btnClearCompare, &QPushButton::clicked, this, &MainWindow::onClearRxCompare);
    connect(m_btnSaveCompare,  &QPushButton::clicked, this, &MainWindow::onSaveRxCompareLog);

    connect(m_rxCompare, &RxCompareEngine::frameProcessed,
            this, &MainWindow::onRxFrameProcessed);
    connect(m_rxCompare, &RxCompareEngine::statusUpdate,
            this, [this](const QString &s) { m_lblCompareResult->setText(s); });
    connect(m_rxCompare, &RxCompareEngine::loopCompleted,
            this, &MainWindow::onRxLoopCompleted);
    connect(m_rxCompare, &RxCompareEngine::dataRateUpdate,
            this, [](double bytesPerSec, double framesPerSec) {
        qDebug() << "Data rate:" << framesPerSec << "fps"
                 << "(" << (bytesPerSec / 1024.0) << "KB/s)";
    });
    connect(m_rxCompare, &RxCompareEngine::limitReached,
            this, [](const QString &limitType, qint64 value) {
        qDebug() << "Limit reached:" << limitType << "=" << value;
    });
    connect(m_rxCompare, &RxCompareEngine::queueWarning,
            this, [](int queueSize) {
        qWarning() << "Queue warning! Size:" << queueSize;
    });

    // Tab 4 clear/save
    connect(m_btnClearRxLive,   &QPushButton::clicked, this, &MainWindow::onClearRxLive);
    connect(m_btnSaveRxLiveLog, &QPushButton::clicked, this, &MainWindow::onSaveRxLiveLog);

    // Tab 5 simulator
    connect(m_btnSimLoadFile,   &QPushButton::clicked, this, &MainWindow::onSimLoadCommandsFromFile);
    connect(m_btnSimAddCmd,     &QPushButton::clicked, this, &MainWindow::onSimAddCommand);
    connect(m_btnSimRemoveCmd,  &QPushButton::clicked, this, &MainWindow::onSimRemoveCommand);
    connect(m_btnSimClearCmds,  &QPushButton::clicked, this, &MainWindow::onSimClearCommands);
    connect(m_btnSimGenerate,   &QPushButton::clicked, this, &MainWindow::onSimGenerateCommands);
    connect(m_btnSimSave8Byte,  &QPushButton::clicked, this, &MainWindow::onSimSave8ByteFile);
    connect(m_btnSimSave26Byte, &QPushButton::clicked, this, &MainWindow::onSimSave26ByteFile);
    connect(m_btnSimStart,      &QPushButton::clicked, this, &MainWindow::onSimStart);
    connect(m_btnSimStop,       &QPushButton::clicked, this, &MainWindow::onSimStop);

    connect(m_simulator, &Simulator::frameGenerated, this, [this](const QByteArray &frame) {
        if (m_serial && m_serial->isOpen())
            m_serial->writeData(frame);
        static int cmdIdx = 0, repIdx = 0;
        onSimFrameSent(m_simulator->loopCount(), cmdIdx++, repIdx, frame);
        if (cmdIdx >= m_simulator->commandCount()) { cmdIdx = 0; repIdx++; }
    });
    connect(m_simulator, &Simulator::loopCompleted,
            this, [this](int loopNum, double loopDurationSec) {
        m_currentSimLoop = loopNum;
        onSimLoopCompleted(loopNum,
                           m_simulator->commandCount() * m_spnSimReps->value(),
                           static_cast<qint64>(loopDurationSec * 1000));
    });
    connect(m_simulator, &Simulator::simulationStopped, this, [this]() {
        onSimAllCompleted(m_simulator->loopCount(), m_simulator->framesSent(), 0);
    });
    connect(m_simulator, &Simulator::commandChanged,
            this, [this](int cmdIndex, int totalCmds, const QString &label) {
        int cur = m_simulator->loopCount() + 1;
        m_currentSimLoop = cur;
        m_lblSimCurrentLoop->setText(m_chkSimForever->isChecked()
                                     ? QString("Sending Loop: %1 (∞)").arg(cur)
                                     : QString("Sending Loop: %1/%2").arg(cur).arg(m_spnSimLoops->value()));
        m_lblSimCurrentLoop->setStyleSheet("color:#00d2ff; border-color:#00d2ff;");
        m_lblSimStatus->setText(QString("Cmd: %1/%2 - %3")
                                .arg(cmdIndex + 1).arg(totalCmds).arg(label));
    });
    connect(m_simulator, &Simulator::progressUpdate,
            this, [this](int cur, int total, int curRep, int totRep) {
        if (total > 0) {
            m_progressSim->setMaximum(total * totRep);
            m_progressSim->setValue(cur * totRep + curRep);
        }
    });
    connect(m_simulator, &Simulator::simulationStarted, this, [this]() {
        m_currentSimLoop = 1;
        m_lblSimStatus->setText("Simulator: Running...");
        m_lblSimCurrentLoop->setText(m_chkSimForever->isChecked()
                                     ? "Sending Loop: 1 (∞)"
                                     : QString("Sending Loop: 1/%1").arg(m_spnSimLoops->value()));
        m_lblSimCurrentLoop->setStyleSheet("color:#00d2ff; border-color:#00d2ff;");
        m_lblSimLoopTime->setText("Loop Time: --");
        m_lblSimLoopTime->setStyleSheet("color:#888; border-color:#888;");
    });
    connect(m_chkSimForever, &QCheckBox::toggled, this, [this](bool checked) {
        m_spnSimLoops->setEnabled(!checked);
    });

    // ═══════════════════════════════════════════════════════════
    //  TAB 6 - Enhanced Offline Compare Connections
    // ═══════════════════════════════════════════════════════════

    // ── Single File Compare ─────────────────────────────────────
    connect(m_btnLoadExpectedSingle, &QPushButton::clicked, this, [this]() {
        QString fp = QFileDialog::getOpenFileName(this, "Load Expected Commands",
                                                  QDir::currentPath(), "Text Files (*.txt);;All Files (*)");
        if (fp.isEmpty()) return;

        m_expectedFilePathSingle = fp;
        QString fileName = QFileInfo(fp).fileName();
        m_lblExpectedFileSingle->setText(fileName);
        m_lblExpectedFileSingle->setStyleSheet("color:#00b894; font-weight:bold; padding:4px; border:1px solid #00b894;");

        checkSingleCompareReady();
    });

    connect(m_btnLoadReceivedSingle, &QPushButton::clicked, this, [this]() {
        QString fp = QFileDialog::getOpenFileName(this, "Load Received Data",
                                                  QDir::currentPath(), "Text Files (*.txt);;All Files (*)");
        if (fp.isEmpty()) return;

        m_receivedFilePathSingle = fp;
        QString fileName = QFileInfo(fp).fileName();
        m_lblReceivedFileSingle->setText(fileName);
        m_lblReceivedFileSingle->setStyleSheet("color:#00b894; font-weight:bold; padding:4px; border:1px solid #00b894;");

        checkSingleCompareReady();
    });

    connect(m_btnStartSingleCompare, &QPushButton::clicked, this, &MainWindow::onStartSingleFileCompare);

    // ── Multiple File Compare ───────────────────────────────────
    connect(m_btnLoadExpectedMulti, &QPushButton::clicked, this, [this]() {
        QString fp = QFileDialog::getOpenFileName(this, "Load Expected Commands",
                                                  QDir::currentPath(), "Text Files (*.txt);;All Files (*)");
        if (fp.isEmpty()) return;

        m_expectedFilePathMulti = fp;
        QString fileName = QFileInfo(fp).fileName();
        m_lblExpectedFileMulti->setText(fileName);
        m_lblExpectedFileMulti->setStyleSheet("color:#00b894; font-weight:bold; padding:4px; border:1px solid #00b894;");

        checkMultiCompareReady();
    });

    connect(m_btnAddReceivedFile, &QPushButton::clicked, this, [this]() {
        QStringList files = QFileDialog::getOpenFileNames(this, "Add Received Files",
                                                           QDir::currentPath(), "Text Files (*.txt);;All Files (*)");
        for (const QString &fp : files) {
            if (!m_receivedFilePathsMulti.contains(fp)) {
                m_receivedFilePathsMulti.append(fp);
                QString displayName = QFileInfo(fp).fileName();
                QListWidgetItem *item = new QListWidgetItem(displayName);
                item->setData(Qt::UserRole, fp);  // Store full path in user data
                item->setToolTip(fp);  // Show full path as tooltip
                m_listReceivedFiles->addItem(item);
            }
        }
        checkMultiCompareReady();
        statusBar()->showMessage(QString("Added %1 files. Total: %2").arg(files.size()).arg(m_receivedFilePathsMulti.size()), 3000);
    });

    connect(m_btnRemoveReceivedFile, &QPushButton::clicked, this, [this]() {
        int row = m_listReceivedFiles->currentRow();
        if (row >= 0) {
            m_receivedFilePathsMulti.removeAt(row);
            delete m_listReceivedFiles->takeItem(row);
            checkMultiCompareReady();
            statusBar()->showMessage(QString("File removed. Remaining: %1").arg(m_receivedFilePathsMulti.size()), 2000);
        } else {
            QMessageBox::information(this, "No Selection", "Please select a file to remove");
        }
    });

    connect(m_btnClearReceivedFiles, &QPushButton::clicked, this, [this]() {
        if (QMessageBox::question(this, "Clear Files",
                                  QString("Remove all %1 received files from list?").arg(m_receivedFilePathsMulti.size())) == QMessageBox::Yes) {
            m_receivedFilePathsMulti.clear();
            m_listReceivedFiles->clear();
            checkMultiCompareReady();
            statusBar()->showMessage("All files cleared", 2000);
        }
    });

    connect(m_btnStartMultiCompare, &QPushButton::clicked, this, &MainWindow::onStartMultiFileCompare);

    // ── Common Controls ─────────────────────────────────────────
    connect(m_btnCancelAnyCompare, &QPushButton::clicked, this, [this]() {
        m_dataCompare->stopCompare();
        m_isMultiFileRunning = false;
        m_btnCancelAnyCompare->setEnabled(false);
        m_btnStartSingleCompare->setEnabled(!m_expectedFilePathSingle.isEmpty() && !m_receivedFilePathSingle.isEmpty());
        m_btnStartMultiCompare->setEnabled(!m_expectedFilePathMulti.isEmpty() && !m_receivedFilePathsMulti.isEmpty());
        m_lblCompareStatus->setText("Cancelled");
    });

    connect(m_btnSaveAnyCompareLog, &QPushButton::clicked, this, &MainWindow::onSaveEnhancedCompareLog);

    // DataCompare connections - shared by both modes
    connect(m_dataCompare, &DataCompare::progressUpdate, this, [this](int current, int total, const QString &status) {
        int currentTab = m_offlineCompareTabWidget->currentIndex();
        if (currentTab == 0) {  // Single file
            m_progressSingleCompare->setMaximum(total);
            m_progressSingleCompare->setValue(current);
        } else {  // Multiple files
            // For multi-file, show overall progress
            if (m_isMultiFileRunning) {
                int fileProgress = (m_currentMultiFileIndex * 100) / m_receivedFilePathsMulti.size();
                int subProgress = (current * 100) / qMax(total, 1);
                int overallProgress = fileProgress + (subProgress / m_receivedFilePathsMulti.size());
                m_progressMultiCompare->setValue(overallProgress);
            } else {
                m_progressMultiCompare->setMaximum(total);
                m_progressMultiCompare->setValue(current);
            }
        }
        m_lblCompareStatus->setText(status);
    });

    connect(m_dataCompare, &DataCompare::compareComplete, this, [this](const CompareResult &result) {
        int currentTab = m_offlineCompareTabWidget->currentIndex();

        if (currentTab == 0) {
            // Single file mode completion
            updateSingleFileDetailedResults(result);
            m_btnCancelAnyCompare->setEnabled(false);
            m_btnSaveAnyCompareLog->setEnabled(true);
            m_btnStartSingleCompare->setEnabled(true);
            m_lblCompareStatus->setText("Single file compare completed");

            // Show summary
            QString summaryMsg = (result.totalMissedBoth == 0)
                ? QString("✅ PERFECT MATCH!\n\nAll %1 loops passed.").arg(result.completeLoops)
                : QString("❌ COMPARISON FAILED\n\nPassed: %1\nFailed: %2\nMatch Rate: %3%")
                  .arg(result.completeLoops).arg(result.partialLoops).arg(result.matchPercentage, 0, 'f', 2);

            QMessageBox::information(this, "Single File Compare Complete", summaryMsg);

        } else {
            // ✅ FIX: Multi-file mode completion (merged comparison)
            m_btnStartMultiCompare->setEnabled(true);
            m_btnCancelAnyCompare->setEnabled(false);
            m_btnSaveAnyCompareLog->setEnabled(true);
            m_lblCompareStatus->setText("Multi-file compare completed");

            // Count pass/fail from table
            int passCount = 0, failCount = 0;
            for (int i = 0; i < m_tableMultiResults->rowCount(); ++i) {
                QTableWidgetItem *statusItem = m_tableMultiResults->item(i, 6);
                if (statusItem && statusItem->text() == "PASS") passCount++;
                else failCount++;
            }

            QString mode = result.isDualFileMode ? "Dual-File" : "Single-File";
            QString summaryMsg = QString("%1 Multi-File Compare Complete!\n\nFiles: %2\nTotal Loops: %3\nPassed: %4\nFailed: %5\nSuccess Rate: %6%\nOverall Match Rate: %7%")
                                .arg(mode)
                                .arg(m_receivedFilePathsMulti.size())
                                .arg(result.totalLoops)
                                .arg(passCount)
                                .arg(failCount)
                                .arg(result.totalLoops > 0 ? (passCount * 100.0 / result.totalLoops) : 0, 0, 'f', 1)
                                .arg(result.matchPercentage, 0, 'f', 2);

            QMessageBox::information(this, "Multi-File Compare Complete", summaryMsg);
        }
    });

    // ✅ FIX: Correct parameter order for loopFound signal
    connect(m_dataCompare, &DataCompare::loopFound, this,
            [this](int loopNum, int matchedBoth, int matchedFile1Only,
                   int matchedFile2Only, int missedBoth, int totalExpected)
    {
        onDataCompareLoopFound(loopNum, matchedBoth, matchedFile1Only,
                              matchedFile2Only, missedBoth, totalExpected);
    });
    connect(m_dataCompare, &DataCompare::errorOccurred, this, [this](const QString &err)
    {
        QMessageBox::warning(this, "Compare Error", err);
        m_lblCompareStatus->setText("Error: " + err);
        m_isMultiFileRunning = false;
        m_btnCancelAnyCompare->setEnabled(false);
    });

    // ═══════════════════════════════════════════════════════════
    //  TAB 7 - Frame Counter Connections
    // ═══════════════════════════════════════════════════════════
    connect(m_btnLoadFrameCounterFile, &QPushButton::clicked, this, &MainWindow::onLoadFrameCounterFile);
    connect(m_btnStartFrameCounter, &QPushButton::clicked, this, &MainWindow::onStartFrameCounter);
    connect(m_btnStopFrameCounter, &QPushButton::clicked, this, &MainWindow::onStopFrameCounter);
    connect(m_btnSaveFrameCounterLog, &QPushButton::clicked, this, &MainWindow::onSaveFrameCounterLog);

    // Switch connections
    connect(m_switchRepeat26, &ToggleSwitch::toggled,
            this, [this](bool checked) {
        if (!checked)
            m_lastFrame26.clear();
        statusBar()->showMessage(
                    QString("26-Byte Repetition: %1")
                    .arg(checked ? "ON (all frames)" : "OFF (unique only)"),
                    2000);
    });

    connect(m_switchRepeat8, &ToggleSwitch::toggled,
            this, [this](bool checked) {
        if (!checked)
            m_lastFrame8.clear();
        statusBar()->showMessage(
                    QString("8-Byte Repetition: %1")
                    .arg(checked ? "ON (all frames)" : "OFF (unique only)"),
                    2000);
    });
}

// Implementation:
void MainWindow::updateSingleFileDetailedResults(const CompareResult &result)
{
    // Update the Details column with actual missed command information
    for (int i = 0; i < qMin(result.loopResults.size(), m_tableSingleResults->rowCount()); ++i) {
        const LoopResult &lr = result.loopResults.at(i);

        if (lr.missedBoth == 0) {
            // All commands found - just show "PASS"
            QTableWidgetItem *detailItem = m_tableSingleResults->item(i, 4);
            if (detailItem) {
                detailItem->setText("All commands found");
                detailItem->setForeground(QColor("#00b894"));
            }
        } else {
            // Show detailed missed commands
            QStringList missedDetails;

            // Get missed command details from the result
            for (auto it = lr.commandMatchSource.constBegin();
                 it != lr.commandMatchSource.constEnd(); ++it) {
                if (it.value() == NO_MATCH) {
                    int cmdIndex = it.key();
                    if (cmdIndex >= 0 && cmdIndex < m_dataCompare->expectedCommands().size()) {
                        QByteArray missedCmd = m_dataCompare->expectedCommands().at(cmdIndex);
                        QString cmdHex = CommandManager::toHexString(missedCmd);
                        missedDetails << QString("Cmd[%1]: %2").arg(cmdIndex + 1).arg(cmdHex);
                    }
                }
            }

            QString detailText;
            if (missedDetails.size() <= 3) {
                // Show all missed commands if 3 or fewer
                detailText = missedDetails.join("; ");
            } else {
                // Show first 3 and count
                detailText = missedDetails.mid(0, 3).join("; ") +
                            QString("... +%1 more").arg(missedDetails.size() - 3);
            }

            QTableWidgetItem *detailItem = m_tableSingleResults->item(i, 4);
            if (detailItem) {
                detailItem->setText(detailText);
                detailItem->setToolTip(missedDetails.join("\n"));  // Full details in tooltip
                detailItem->setForeground(QColor("#ff6b6b"));
            }
        }
    }
}
// ═══════════════════════════════════════════════════════════
//  GLOBAL START / STOP
// ═══════════════════════════════════════════════════════════
void MainWindow::onGlobalStart()
{
    if (!m_serial->isOpen()) {
        QMessageBox::warning(this, "Not Connected",
                             "Please connect to serial port first.");
        return;
    }
    startAll();
    statusBar()->showMessage("All monitors started");
}

void MainWindow::onGlobalStop()
{
    stopAll();
    statusBar()->showMessage("All monitors stopped");
}

void MainWindow::startAll()
{
    if (!m_serial->isOpen())
        return;

    m_serial->Createofflinedatafile();

    // ── Fresh reset of all state before (re)starting ───────
    m_pending26.clear();
    m_pending8.clear();
    m_pendingRxLive.clear();

    if (!m_is26Running) {
        m_frameCount26 = 0;
        m_table26->setRowCount(0);
        m_timer26.start();
        m_csv26->startNewLog({"DateTime", "Frame (26 Bytes)", "Status"});
        m_is26Running = true;
        m_lblStatus26->setText("Status: Running | Frames: 0");
        m_lblStatus26->setStyleSheet("color:#00b894; font-weight:bold;");
    }

    if (!m_is8Running) {
        m_frameCount8 = 0;
        m_table8->setRowCount(0);
        m_timer8.start();
        m_csv8->startNewLog({"DateTime", "Extracted (8 Bytes)",
                             "Full Frame (26 Bytes)", "Status"});
        m_is8Running = true;
        m_lblStatus8->setText("Status: Running | Frames: 0");
        m_lblStatus8->setStyleSheet("color:#00b894; font-weight:bold;");
    }

    if (!m_rxLiveRunning) {
        m_frameCountRxLive = 0;
        m_rxLiveTextDisplay->clear();
        m_timerRxLive.start();
        // ✅ FIX: Corrected CSV headers to match data
        m_csvRxLive->startNewLog({
                                     "DateTime", "26-Byte Frame", "8-Byte Cmd", "Frame Counter", "Counter Diff",
                                     "Main BMU", "Red BMU", "Relay A", "Relay B",
                                     "Data Lock", "Carrier Lock", "ADC Below Max", "ADC Above Min",
                                     "TC Main/Red", "Normal Cnt", "Cont Cnt", "New Cmd", "Normal Cmd", "Cont Cmd"
                                 });
        m_rxLiveRunning = true;
        m_lblRxLiveStatus->setText("Status: Running");
        m_lblRxLiveStatus->setStyleSheet("color:#00b894; font-weight:bold;");
        m_lblRxLiveCount->setText("Frames: 0");
    }

    if (!m_isRxCompareRunning && m_cmdManager->commandCount() > 0)
        startRxCompare();

    // Start both timers
    if (!m_uiUpdateTimer->isActive()) m_uiUpdateTimer->start();
    if (!m_csvFlushTimer->isActive()) m_csvFlushTimer->start();

    updateGlobalStartStop();
}

void MainWindow::stopAll()
{
    if (m_is26Running)        stop26Monitor();
    if (m_is8Running)         stop8Monitor();
    if (m_rxLiveRunning)      stopRxLive();
    if (m_isRxCompareRunning) stopRxCompare();

    m_uiUpdateTimer->stop();
    m_csvFlushTimer->stop();

    m_serial->StopSaveData();
    updateGlobalStartStop();
}

void MainWindow::updateGlobalStartStop()
{
    bool anyRunning = m_is26Running || m_is8Running
            || m_rxLiveRunning || m_isRxCompareRunning;

    m_btnGlobalStop->setEnabled(anyRunning);
    m_btnGlobalStart->setEnabled(!anyRunning && m_serial->isOpen());

    if (anyRunning) {
        m_lblGlobalStatus->setText("● Running");
        m_lblGlobalStatus->setStyleSheet("color:#00b894; font-weight:bold;");
    } else {
        m_lblGlobalStatus->setText("● All Stopped");
        m_lblGlobalStatus->setStyleSheet("color:#ff6b6b;");
    }
}

// ═══════════════════════════════════════════════════════════
//  INTERNAL MONITOR START / STOP
// ═══════════════════════════════════════════════════════════
void MainWindow::start26Monitor()
{
    m_frameCount26 = 0;
    m_pending26.clear();
    m_table26->setRowCount(0);
    m_timer26.start();
    m_csv26->startNewLog({"DateTime", "Frame (26 Bytes)", "Status"});
    m_is26Running = true;
    m_lblStatus26->setText("Status: Running | Frames: 0");
    m_lblStatus26->setStyleSheet("color:#00b894; font-weight:bold;");
}

void MainWindow::stop26Monitor()
{
    m_is26Running = false;

    // Drain remaining frames before stopping
    while (!m_pending26.isEmpty()) {
        int limit = qMin(m_pending26.size(), 200);
        for (int i = 0; i < limit; ++i) {
            const QByteArray &frame = m_pending26.at(i);
            if (!m_switchRepeat26->isChecked())
            {
                if (frame == m_lastFrame26) continue;
                m_lastFrame26 = frame;
            }
            m_frameCount26++;
            addLogEntry26(frame, "OK");
        }
        m_pending26.erase(m_pending26.begin(),
                          m_pending26.begin() + limit);
    }
    m_csv26->flush();
    m_csv26->close();

    m_lblStatus26->setText(
                QString("Status: Stopped | Frames: %1 | Time: %2 s")
                .arg(m_frameCount26)
                .arg(m_timer26.elapsed() / 1000.0, 0, 'f', 1));
    m_lblStatus26->setStyleSheet("color:#ff6b6b;");

    if (!m_is26Running && !m_is8Running
            && !m_rxLiveRunning && !m_isRxCompareRunning)
        m_uiUpdateTimer->stop();

    statusBar()->showMessage(
                QString("26-Byte Monitor stopped. Frames: %1")
                .arg(m_frameCount26));
}

void MainWindow::start8Monitor()
{
    m_frameCount8 = 0;
    m_pending8.clear();
    m_table8->setRowCount(0);
    m_timer8.start();
    m_csv8->startNewLog({"DateTime", "Extracted (8 Bytes)",
                         "Full Frame (26 Bytes)", "Status"});
    m_is8Running = true;
    m_lblStatus8->setText("Status: Running | Frames: 0");
    m_lblStatus8->setStyleSheet("color:#00b894; font-weight:bold;");
}

void MainWindow::stop8Monitor()
{
    m_is8Running = false;

    // Drain remaining frames before stopping
    while (!m_pending8.isEmpty())
    {
        int limit = qMin(m_pending8.size(), 200);
        for (int i = 0; i < limit; ++i)
        {
            const QByteArray &rawFrame = m_pending8.at(i);
            QByteArray extracted =
                    CommandManager::extractCommand(rawFrame);
            if (!m_switchRepeat8->isChecked())
            {
                if (extracted == m_lastFrame8) continue;
                m_lastFrame8 = extracted;
            }
            m_frameCount8++;
            addLogEntry8(extracted, rawFrame, "OK");
        }
        m_pending8.erase(m_pending8.begin(),
                         m_pending8.begin() + limit);
    }
    m_csv8->flush();
    m_csv8->close();

    m_lblStatus8->setText(
                QString("Status: Stopped | Frames: %1 | Time: %2 s")
                .arg(m_frameCount8)
                .arg(m_timer8.elapsed() / 1000.0, 0, 'f', 1));
    m_lblStatus8->setStyleSheet("color:#ff6b6b;");

    if (!m_is26Running && !m_is8Running
            && !m_rxLiveRunning && !m_isRxCompareRunning)
        m_uiUpdateTimer->stop();

    statusBar()->showMessage(
                QString("8-Byte Monitor stopped. Frames: %1")
                .arg(m_frameCount8));
}

void MainWindow::startRxCompare()
{
    m_isRxCompareRunning  = true;
    m_frameCountRxCompare = 0;
    m_tableCompare->setRowCount(0);
    m_timerRxCompare.start();

    // Open CSV with better error handling
    QString logDir  = QDir::currentPath() + "/logs";
    QDir().mkpath(logDir);
    QString csvPath = logDir + "/rxcompare_" +
            QDateTime::currentDateTime().toString("yyyyMMdd_HHmmss") + ".csv";
    m_rxCompareCustomCsv = new QFile(csvPath);
    if (m_rxCompareCustomCsv->open(QIODevice::WriteOnly | QIODevice::Text)) {
        m_rxCompareCsvStream = new QTextStream(m_rxCompareCustomCsv);
        // ✅ FIX: Remove setCodec for Qt6 compatibility
        *m_rxCompareCsvStream
                << "RxCompare Log - "
                << QDateTime::currentDateTime().toString("yyyy-MM-dd HH:mm:ss") << "\n"
                << "Expected Commands: " << m_cmdManager->commandCount() << "\n\n"
                << "\"DateTime\",\"Loop\",\"Received\",\"Missed Commands\",\"Status\"\n";
        m_rxCompareCsvStream->flush();
    } else {
        QMessageBox::warning(this, "CSV Error", "Cannot create CSV log file: " + csvPath);
        delete m_rxCompareCustomCsv;
        m_rxCompareCustomCsv = nullptr;
        return;  // Don't start if CSV fails
    }

    m_rxCompare->setExpectedCommands(m_cmdManager->commands());
    m_rxCompare->setRepetitionCount(m_spnMinRep->value(), m_spnMaxRep->value());
    m_rxCompare->start();

    m_lblCompareResult->setText("RxCompare: Running...");
    m_lblCompareResult->setStyleSheet("color:#00d2ff; border-color:#00d2ff;");
}

void MainWindow::stopRxCompare()
{
    m_isRxCompareRunning = false;
    m_rxCompare->stop();

    if (m_rxCompareCsvStream) {
        m_rxCompareCsvStream->flush();
        delete m_rxCompareCsvStream;
        m_rxCompareCsvStream = nullptr;
    }
    if (m_rxCompareCustomCsv) {
        m_rxCompareCustomCsv->close();
        delete m_rxCompareCustomCsv;
        m_rxCompareCustomCsv = nullptr;
    }
    m_lblCompareResult->setText("RxCompare: Stopped");
    m_lblCompareResult->setStyleSheet("color:#ff6b6b;");
}

void MainWindow::startRxLive()
{
    m_frameCountRxLive = 0;
    m_pendingRxLive.clear();
    m_rxLiveTextDisplay->clear();
    m_timerRxLive.start();
    m_csvRxLive->startNewLog({
                                 "DateTime", "26-Byte Frame", "8-Byte Cmd", "Frame Counter", "Counter Diff",
                                 "Main BMU", "Red BMU", "Relay A", "Relay B",
                                 "Data Lock", "Carrier Lock", "ADC Below Max", "ADC Above Min",
                                 "TC Main/Red", "Normal Cnt", "Cont Cnt", "New Cmd", "Normal Cmd", "Cont Cmd"
                             });
    m_rxLiveRunning = true;
    m_lblRxLiveStatus->setText("Status: Running");
    m_lblRxLiveStatus->setStyleSheet("color:#00b894; font-weight:bold;");
    m_lblRxLiveCount->setText("Frames: 0");
}

void MainWindow::stopRxLive()
{
    m_rxLiveRunning = false;
    // Drain remaining frames before closing
    for (const QByteArray &f : m_pendingRxLive)
        addRxLiveEntry(m_rxDataParser.parseFrame(f));
    m_pendingRxLive.clear();
    m_csvRxLive->flush();
    m_csvRxLive->close();
    m_lblRxLiveStatus->setText("Status: Stopped");
    m_lblRxLiveStatus->setStyleSheet("color:#ff6b6b;");
}

// ═══════════════════════════════════════════════════════════
//  TAB SWITCH
// ═══════════════════════════════════════════════════════════
void MainWindow::onTabChanged(int index)
{
    Q_UNUSED(index);
    statusBar()->showMessage(
                QString("Tab: %1").arg(m_tabWidget->tabText(m_tabWidget->currentIndex())), 1500);
}

// ═══════════════════════════════════════════════════════════
//  FRAME RECEIVED  ← serial thread — queue only, no GUI
// ═══════════════════════════════════════════════════════════
void MainWindow::onFrameReceived(const QByteArray &frame)
{
    if (m_isRxCompareRunning)
    {
        m_frameCountRxCompare++;
        m_rxCompare->feedFrame(frame);
    }
    if (m_is26Running)
        m_pending26.append(frame);
    if (m_is8Running)
        m_pending8.append(frame);
    if (m_rxLiveRunning)
        m_pendingRxLive.append(frame);
}

// ═══════════════════════════════════════════════════════════
//  UI UPDATE TIMER  — 50ms batch drain
// ═══════════════════════════════════════════════════════════
void MainWindow::onUpdateTimer()
{
    // ── 26-Byte queue ──────────────────────────────────────
    if (!m_pending26.isEmpty())
    {
        int limit = qMin(m_pending26.size(), 200);

        m_table26->setUpdatesEnabled(false);
        for (int i = 0; i < limit; ++i)
        {
            const QByteArray &frame = m_pending26.at(i);

            if (!m_switchRepeat26->isChecked())
            {
                if (frame == m_lastFrame26)
                    continue;
                m_lastFrame26 = frame;
            }
            m_frameCount26++;
            addLogEntry26(m_pending26.at(i), "OK");
        }
        m_table26->setUpdatesEnabled(true);
        m_table26->scrollToBottom();

        m_pending26.erase(m_pending26.begin(), m_pending26.begin() + limit);
        m_lblStatus26->setText(
                    QString("Status: Running | Frames: %1 | Time: %2 s | Mode: %3")
                    .arg(m_frameCount26)
                    .arg(m_timer26.elapsed() / 1000.0, 0, 'f', 1)
                    .arg(m_switchRepeat26->isChecked() ? "All" : "Unique"));
    }

    // ── 8-Byte queue ───────────────────────────────────────
    if (!m_pending8.isEmpty())
    {
        int limit = qMin(m_pending8.size(), 200);

        m_table8->setUpdatesEnabled(false);
        for (int i = 0; i < limit; ++i)
        {
            const QByteArray &rawFrame = m_pending8.at(i);
            QByteArray extracted = CommandManager::extractCommand(rawFrame);

            if (!m_switchRepeat8->isChecked())
            {
                if (extracted == m_lastFrame8)
                    continue;
                m_lastFrame8 = extracted;
            }

            m_frameCount8++;
            addLogEntry8(extracted, rawFrame, "OK");
        }
        m_table8->setUpdatesEnabled(true);
        m_table8->scrollToBottom();

        m_pending8.erase(m_pending8.begin(), m_pending8.begin() + limit);
        m_lblStatus8->setText(
                    QString("Status: Running | Frames: %1 | Time: %2 s | Mode: %3")
                    .arg(m_frameCount8)
                    .arg(m_timer8.elapsed() / 1000.0, 0, 'f', 1)
                    .arg(m_switchRepeat8->isChecked() ? "All" : "Unique"));
    }

    // ── RX Live queue ──────────────────────────────────────
    if (!m_pendingRxLive.isEmpty())
    {
        int limit = qMin(m_pendingRxLive.size(), 200);

        // ✅ FIX: Increment counter here (consistent with other monitors)
        m_rxLiveTextDisplay->setUpdatesEnabled(false);
        for (int i = 0; i < limit; ++i) {
            m_frameCountRxLive++;  // Count here, not in addRxLiveEntry
            addRxLiveEntry(m_rxDataParser.parseFrame(m_pendingRxLive.at(i)));
        }
        m_rxLiveTextDisplay->setUpdatesEnabled(true);

        // Scroll only once per batch
        QScrollBar *sb = m_rxLiveTextDisplay->verticalScrollBar();
        sb->setValue(sb->maximum());

        m_pendingRxLive.erase(m_pendingRxLive.begin(),
                              m_pendingRxLive.begin() + limit);
        m_lblRxLiveCount->setText(QString("Frames: %1").arg(m_frameCountRxLive));
    }
}

// ═══════════════════════════════════════════════════════════
//  ENHANCED TABLE ROW MANAGEMENT
// ═══════════════════════════════════════════════════════════
void MainWindow::limitTableRows(QTableWidget *table, int maxRows, int removeCount)
{
    if (table->rowCount() >= maxRows) {
        table->setUpdatesEnabled(false);
        for (int i = 0; i < removeCount; ++i) {
            table->removeRow(0);
        }
        table->setUpdatesEnabled(true);
    }
}

// ═══════════════════════════════════════════════════════════
//  PORT
// ═══════════════════════════════════════════════════════════
void MainWindow::onRefreshPorts()
{
    m_cmbPort->clear();
    QStringList ports = SerialHandler::availablePorts();
    if (ports.isEmpty()) m_cmbPort->addItem("No ports found");
    else                 m_cmbPort->addItems(ports);
}

void MainWindow::onConnectClicked()
{
    QString portName = m_cmbPort->currentText().split(" -").first().trimmed();
    qint32  baud     = m_cmbBaud->currentData().toInt();
    if (m_serial->openPort(portName, baud))
        statusBar()->showMessage(
                    QString("Connected to %1 @ %2 baud").arg(portName).arg(baud));
}

void MainWindow::onDisconnectClicked()
{
    stopAll();
    m_serial->closePort();
    statusBar()->showMessage("Disconnected");
}

void MainWindow::updatePortStatus(bool connected)
{
    m_btnConnect->setEnabled(!connected);
    m_btnDisconnect->setEnabled(connected);
    m_cmbPort->setEnabled(!connected);
    m_cmbBaud->setEnabled(!connected);
    m_btnGlobalStart->setEnabled(connected);

    if (connected) {
        m_lblPortStatus->setText("● Connected");
        m_lblPortStatus->setStyleSheet("color:#00b894; font-weight:bold;");
    } else {
        m_lblPortStatus->setText("● Disconnected");
        m_lblPortStatus->setStyleSheet("color:#ff6b6b; font-weight:bold;");
        m_btnGlobalStart->setEnabled(false);
        m_btnGlobalStop->setEnabled(false);
        m_lblGlobalStatus->setText("● All Stopped");
        m_lblGlobalStatus->setStyleSheet("color:#ff6b6b;");
    }
}

// ═══════════════════════════════════════════════════════════
//  CLEAR / SAVE  (Tab 1)
// ═══════════════════════════════════════════════════════════
void MainWindow::onClear26Monitor()
{
    if (QMessageBox::question(this, "Clear Data",
                              "Clear all 26-byte monitor data?") == QMessageBox::Yes)
    {
        m_table26->setRowCount(0);
        m_frameCount26 = 0;
        m_pending26.clear();
        m_lblStatus26->setText(m_is26Running
                               ? "Status: Running | Frames: 0"
                               : "Status: Idle | Frames: 0");
    }
}

void MainWindow::onSave26Log()
{
    if (m_table26->rowCount() == 0)
    {
        QMessageBox::information(this, "No Data", "No data to save");
        return;
    }
    QString fp = QFileDialog::getSaveFileName(this, "Save 26-Byte Log",
                                              QDir::currentPath() + "/26byte_" +
                                              QDateTime::currentDateTime().toString("yyyyMMdd_HHmmss") + ".txt",
                                              "Text Files (*.txt);;CSV Files (*.csv)");
    if (fp.isEmpty()) return;

    QFile file(fp);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text))
    {
        QMessageBox::warning(this, "Save Error", "Cannot write to file");
        return;
    }
    QTextStream out(&file);
    // ✅ FIX: Remove setCodec for Qt6 compatibility
    out << "26-Byte Monitor Log - "
        << "\"" << QDateTime::currentDateTime().toString("yyyy-MM-dd HH:mm:ss") << "\"" << "\n"
        << "Total Frames: " << m_table26->rowCount() << "\n\n";

    bool csv = fp.endsWith(".csv");
    if (csv) out << "\"DateTime\",\"Frame (26 Bytes)\",\"Status\"\n";

    for (int r = 0; r < m_table26->rowCount(); ++r) {
        for (int c = 0; c < m_table26->columnCount(); ++c)
        {
            auto *item = m_table26->item(r, c);
            if (csv) { if (item) out << "\"" << item->text() << "\""; }
            else      { if (item) out << item->text(); }
            if (c < m_table26->columnCount() - 1) out << (csv ? "," : "\t");
        }
        out << "\n";
    }
    file.close();
    QMessageBox::information(this, "Save Complete",
                             QString("Saved %1 frames to:\n%2").arg(m_table26->rowCount()).arg(fp));
}

void MainWindow::addLogEntry26(const QByteArray &frame, const QString &status)
{
    QString dt  = QDateTime::currentDateTime().toString("yyyy-MM-dd HH:mm:ss.zzz");
    QString hex = CommandManager::toHexString(frame);

    // ✅ FIX: Enhanced table row management
    limitTableRows(m_table26);

    int row = m_table26->rowCount();
    m_table26->insertRow(row);
    m_table26->setItem(row, 0, new QTableWidgetItem(dt));
    m_table26->setItem(row, 1, new QTableWidgetItem(hex));
    QTableWidgetItem *si = new QTableWidgetItem(status);
    si->setForeground(status == "OK" ? QColor("#00b894") : QColor("#ff6b6b"));
    m_table26->setItem(row, 2, si);

    // CSV write — flushed by m_csvFlushTimer every 500ms
    m_csv26->logRow({"\"" + dt + "\"", hex, status});
}

// ═══════════════════════════════════════════════════════════
//  CLEAR / SAVE  (Tab 2)
// ═══════════════════════════════════════════════════════════
void MainWindow::onClear8Monitor()
{
    if (QMessageBox::question(this, "Clear Data",
                              "Clear all 8-byte monitor data?") == QMessageBox::Yes) {
        m_table8->setRowCount(0);
        m_frameCount8 = 0;
        m_pending8.clear();
        m_lblStatus8->setText(m_is8Running
                              ? "Status: Running | Frames: 0"
                              : "Status: Idle | Frames: 0");
    }
}

void MainWindow::onSave8Log()
{
    if (m_table8->rowCount() == 0)
    {
        QMessageBox::information(this, "No Data", "No data to save");
        return;
    }
    QString fp = QFileDialog::getSaveFileName(this, "Save 8-Byte Log",
                                              QDir::currentPath() + "/8byte_" +
                                              QDateTime::currentDateTime().toString("yyyyMMdd_HHmmss") + ".txt",
                                              "Text Files (*.txt);;CSV Files (*.csv)");
    if (fp.isEmpty()) return;

    QFile file(fp);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        QMessageBox::warning(this, "Save Error", "Cannot write to file");
        return;
    }
    QTextStream out(&file);
    // ✅ FIX: Remove setCodec for Qt6 compatibility
    out << "8-Byte Monitor Log - "
        <<  "\"" << QDateTime::currentDateTime().toString("yyyy-MM-dd HH:mm:ss") << "\"" << "\n"
        << "Total Frames: " << m_table8->rowCount() << "\n\n";

    bool csv = fp.endsWith(".csv");
    if (csv)
        out << "\"DateTime\",\"Extracted (8 Bytes)\","
               "\"Full Frame (26 Bytes)\",\"Status\"\n";

    for (int r = 0; r < m_table8->rowCount(); ++r) {
        for (int c = 0; c < m_table8->columnCount(); ++c) {
            auto *item = m_table8->item(r, c);
            if (csv) { if (item) out << "\"" << item->text() << "\""; }
            else      { if (item) out << item->text(); }
            if (c < m_table8->columnCount() - 1) out << (csv ? "," : "\t");
        }
        out << "\n";
    }
    file.close();
    QMessageBox::information(this, "Save Complete",
                             QString("Saved %1 frames to:\n%2").arg(m_table8->rowCount()).arg(fp));
}

void MainWindow::addLogEntry8(const QByteArray &extracted,
                              const QByteArray &fullFrame,
                              const QString &status)
{
    QString dt           = QDateTime::currentDateTime().toString("yyyy-MM-dd HH:mm:ss.zzz");
    QString hexExtracted = CommandManager::toHexString(extracted);
    QString hexFull      = CommandManager::toHexString(fullFrame);

    // ✅ FIX: Enhanced table row management
    limitTableRows(m_table8);

    int row = m_table8->rowCount();
    m_table8->insertRow(row);
    m_table8->setItem(row, 0, new QTableWidgetItem(dt));
    m_table8->setItem(row, 1, new QTableWidgetItem(hexExtracted));
    m_table8->setItem(row, 2, new QTableWidgetItem(hexFull));
    QTableWidgetItem *si = new QTableWidgetItem(status);
    si->setForeground(status == "OK" ? QColor("#00b894") : QColor("#ff6b6b"));
    m_table8->setItem(row, 3, si);

    m_csv8->logRow({"\"" + dt + "\"", hexExtracted, hexFull, status});
}

// ═══════════════════════════════════════════════════════════
//  COMMAND MANAGEMENT
// ═══════════════════════════════════════════════════════════
void MainWindow::onLoadCommandsFromFile()
{
    QString fp = QFileDialog::getOpenFileName(this, "Load Commands",
                                              QDir::currentPath(), "Text Files (*.txt);;All Files (*)");
    if (!fp.isEmpty()) m_cmdManager->loadFromFile(fp);
}

void MainWindow::onAddCommand()
{
    QString input = QInputDialog::getText(this, "Add Command",
                                          "Enter 8-byte hex command (e.g., 08 00 00 FF 00 00 00 00):");
    if (!input.isEmpty()) {
        QByteArray cmd = CommandManager::parseHexLine(input);
        if (cmd.size() == 8) m_cmdManager->addCommand(cmd);
        else QMessageBox::warning(this, "Invalid Command",
                                  QString("Expected 8 bytes, got %1").arg(cmd.size()));
    }
}

void MainWindow::onRemoveCommand()
{
    int row = m_tableCommands->currentRow();
    if (row >= 0) m_cmdManager->removeCommand(row);
}

void MainWindow::onClearCommands()
{
    if (QMessageBox::question(this, "Clear Commands",
                              "Remove all commands?") == QMessageBox::Yes)
        m_cmdManager->clearCommands();
}

void MainWindow::onSaveCommandsToFile()
{
    QString fp = QFileDialog::getSaveFileName(this, "Save Commands",
                                              QDir::currentPath() + "/commands.txt", "Text Files (*.txt)");
    if (!fp.isEmpty() && m_cmdManager->saveToFile(fp))
        statusBar()->showMessage("Commands saved to: " + fp, 3000);
}

void MainWindow::onGenerateCommands()
{
    int count = m_spnGenCount->value();
    QList<QByteArray> cmds = CommandManager::generateCommands(count);
    m_cmdManager->setCommands(cmds);
    emit m_cmdManager->commandsChanged();
    statusBar()->showMessage(QString("Generated %1 commands").arg(count), 3000);
}

void MainWindow::onGenerateToFile()
{
    int count = m_spnGenFileCount->value();
    QString fp = QFileDialog::getSaveFileName(this, "Save Generated Commands",
                                              QDir::currentPath() + QString("/generated_%1_cmds.txt").arg(count),
                                              "Text Files (*.txt)");
    if (fp.isEmpty()) return;

    QList<QByteArray> cmds = CommandManager::generateCommands(count);
    m_cmdManager->setCommands(cmds);
    emit m_cmdManager->commandsChanged();

    if (m_cmdManager->saveToFile(fp))
    {
        QString fp26 = fp;
        fp26.replace(".txt", "_frames26.txt");
        QFile f(fp26);
        if (f.open(QIODevice::WriteOnly | QIODevice::Text))
        {
            QTextStream out(&f);
            for (const QByteArray &cmd : cmds)
                out << CommandManager::toHexString(CommandManager::buildFrame(cmd)) << "\n";
            f.close();
        }
        QMessageBox::information(this, "Generated",
                                 QString("Generated %1 commands:\n8-byte: %2\n26-byte: %3")
                                 .arg(count).arg(fp).arg(fp26));
    }
}

// ═══════════════════════════════════════════════════════════
//  RXCOMPARE SLOTS
// ═══════════════════════════════════════════════════════════
void MainWindow::onClearRxCompare()
{
    if (QMessageBox::question(this, "Clear Data","Clear all RxCompare results?") == QMessageBox::Yes)
    {
        m_tableCompare->setRowCount(0);
        m_lblCompareResult->setText("RxCompare: Idle");
    }
}

void MainWindow::onSaveRxCompareLog()
{
    if (m_tableCompare->rowCount() == 0)
    {
        QMessageBox::information(this, "No Data", "No data to save");
        return;
    }
    QString fp = QFileDialog::getSaveFileName(this, "Save RxCompare Log",
                                              QDir::currentPath() + "/Rxcompare_results_" +
                                              QDateTime::currentDateTime().toString("yyyyMMdd_HHmmss") + ".txt",
                                              "Text Files (*.txt);;CSV Files (*.csv)");
    if (fp.isEmpty()) return;

    QFile file(fp);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text))
    {
        QMessageBox::warning(this, "Save Error", "Cannot write to file");
        return;
    }
    QTextStream out(&file);
    // ✅ FIX: Remove setCodec for Qt6 compatibility
    out << "RxCompare Results - "
        << QDateTime::currentDateTime().toString("yyyy-MM-dd HH:mm:ss") << "\n"
        << "Total Loops: " << m_tableCompare->rowCount() << "\n\n";

    bool csv = fp.endsWith(".csv");
    for (int c = 0; c < m_tableCompare->columnCount(); ++c)
    {
        if (csv) out << "\"" << m_tableCompare->horizontalHeaderItem(c)->text() << "\"";
        else     out << m_tableCompare->horizontalHeaderItem(c)->text();
        if (c < m_tableCompare->columnCount() - 1) out << (csv ? "," : "\t");
    }
    out << "\n";
    for (int r = 0; r < m_tableCompare->rowCount(); ++r)
    {
        for (int c = 0; c < m_tableCompare->columnCount(); ++c)
        {
            auto *item = m_tableCompare->item(r, c);
            if (csv) { if (item) out << "\"" << item->text() << "\""; }
            else      { if (item) out << item->text(); }
            if (c < m_tableCompare->columnCount() - 1) out << (csv ? "," : "\t");
        }
        out << "\n";
    }
    file.close();
    QMessageBox::information(this, "Save Complete",
                             QString("Saved %1 loops to:\n%2").arg(m_tableCompare->rowCount()).arg(fp));
}

void MainWindow::onRxLoopCompleted(const RxCompareResult &result)
{
    if (result.matchedCommands < 2) return;
    addRxCompareEntry(result);

    if (result.matchedCommands == result.totalCommands
            && result.missedCommandIndices.isEmpty())
    {
        m_lblCompareResult->setText(QString("✅ PASS - Loop %1: %2/%3").arg(result.loopNumber).arg(result.matchedCommands).arg(result.totalCommands));
        m_lblCompareResult->setStyleSheet("color:#00b894; border-color:#00b894;");
    }
    else
    {
        int missed = result.totalCommands - result.matchedCommands;
        m_lblCompareResult->setText(
                    QString("❌ FAIL - Loop %1: %2/%3 (Missed:%4)")
                    .arg(result.loopNumber).arg(result.matchedCommands)
                    .arg(result.totalCommands).arg(missed));
        m_lblCompareResult->setStyleSheet("color:#ff6b6b; border-color:#ff6b6b;");
    }
}

void MainWindow::onRxFrameProcessed(const QByteArray &frame26,
                                    const QByteArray &extracted8,
                                    int cmdIndex, bool isMatch, bool isSkipped)
{
    Q_UNUSED(frame26); Q_UNUSED(extracted8);
    Q_UNUSED(cmdIndex); Q_UNUSED(isMatch); Q_UNUSED(isSkipped);
}

void MainWindow::addRxCompareEntry(const RxCompareResult &result)
{
    QString dt = result.dateTime.isEmpty()
            ? QDateTime::currentDateTime().toString("yyyy-MM-dd HH:mm:ss.zzz")
            : result.dateTime;

    QString received = QString("%1/%2")
            .arg(result.matchedCommands).arg(result.totalCommands);

    QStringList issueStrs;
    for (int idx : result.missedCommandIndices)
        if (idx >= 0 && idx < m_cmdManager->commandCount())
            issueStrs << QString("Missed:Cmd%1[%2]")
                         .arg(idx + 1)
                         .arg(CommandManager::toHexString(m_cmdManager->commandAt(idx)));
    for (const QByteArray &cmd : result.extraCommandsList)
        issueStrs << QString("Extra:[%1]").arg(CommandManager::toHexString(cmd));

    QString issues = issueStrs.isEmpty() ? "None" : issueStrs.join("; ");

    // ✅ FIX: Enhanced table row management
    limitTableRows(m_tableCompare);

    int row = m_tableCompare->rowCount();
    m_tableCompare->insertRow(row);
    m_tableCompare->setItem(row, 0, new QTableWidgetItem(dt));
    m_tableCompare->setItem(row, 1, new QTableWidgetItem(QString::number(result.loopNumber)));
    m_tableCompare->setItem(row, 2, new QTableWidgetItem(received));

    QTableWidgetItem *issueItem = new QTableWidgetItem(issues);
    issueItem->setToolTip(issues);
    if (!result.missedCommandIndices.isEmpty() && !result.extraCommandsList.isEmpty())
        issueItem->setForeground(QColor("#d63031"));
    else if (!result.missedCommandIndices.isEmpty())
        issueItem->setForeground(QColor("#fdcb6e"));
    else if (!result.extraCommandsList.isEmpty())
        issueItem->setForeground(QColor("#e17055"));
    else
        issueItem->setForeground(QColor("#00b894"));
    m_tableCompare->setItem(row, 3, issueItem);

    bool allMatched = (result.matchedCommands == result.totalCommands);
    bool hasExtras  = (result.extraCommands > 0);
    int  missed     = result.totalCommands - result.matchedCommands;

    QString statusText;
    QColor  statusColor;
    if (allMatched && !hasExtras) {
        statusText  = QString("PASS %1/%2").arg(result.matchedCommands).arg(result.totalCommands);
        statusColor = QColor("#00b894");
    } else {
        if (hasExtras && missed > 0)
            statusText = QString("FAIL %1/%2 (Missed:%3, Extra:%4)")
                    .arg(result.matchedCommands).arg(result.totalCommands)
                    .arg(missed).arg(result.extraCommands);
        else if (hasExtras)
            statusText = QString("FAIL %1/%2 (Extra:%3)")
                    .arg(result.matchedCommands).arg(result.totalCommands)
                    .arg(result.extraCommands);
        else
            statusText = QString("FAIL %1/%2 (Missed:%3)")
                    .arg(result.matchedCommands).arg(result.totalCommands).arg(missed);
        statusColor = QColor("#ff6b6b");
    }
    QTableWidgetItem *si = new QTableWidgetItem(statusText);
    si->setForeground(statusColor);
    m_tableCompare->setItem(row, 4, si);
    m_tableCompare->scrollToBottom();

    if (m_rxCompareCsvStream) {
        auto esc = [](const QString &s) -> QString {
            if (s.contains(',') || s.contains('"') || s.contains('\n')) {
                QString e = s; e.replace("\"", "\"\""); return "\"" + e + "\"";
            }
            return s;
        };
        *m_rxCompareCsvStream
                << dt << "," << result.loopNumber << ","
                << received << "," << esc(issues) << "," << esc(statusText) << "\n";
    }
}

// ═══════════════════════════════════════════════════════════
//  RX DATA LIVE clear/save
// ═══════════════════════════════════════════════════════════
void MainWindow::onClearRxLive()
{
    if (QMessageBox::question(this, "Clear Data",
                              "Clear all RX Live data?") == QMessageBox::Yes) {
        m_rxLiveTextDisplay->clear();
        m_frameCountRxLive = 0;
        m_pendingRxLive.clear();
        m_lblRxLiveCount->setText("Frames: 0");
    }
}

void MainWindow::onSaveRxLiveLog()
{
    if (m_rxLiveTextDisplay->document()->isEmpty())
    {
        QMessageBox::information(this, "No Data", "No data to save");
        return;
    }
    QString fp = QFileDialog::getSaveFileName(this, "Save RX Live Log",
                                              QDir::currentPath() + "/rxlive_" +
                                              QDateTime::currentDateTime().toString("yyyyMMdd_HHmmss") + ".txt",
                                              "Text Files (*.txt)");
    if (fp.isEmpty()) return;

    QFile file(fp);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        QMessageBox::warning(this, "Save Error", "Cannot write to file");
        return;
    }
    QTextStream out(&file);
    // ✅ FIX: Remove setCodec for Qt6 compatibility
    out << m_rxLiveTextDisplay->toPlainText();
    file.close();
    QMessageBox::information(this, "Save Complete",
                             QString("Saved RX Live log to:\n%1").arg(fp));
}

// ═══════════════════════════════════════════════════════════
//  addRxLiveEntry
// ═══════════════════════════════════════════════════════════
void MainWindow::addRxLiveEntry(const RxDataFields &fields)
{
    // ✅ FIX: Don't increment here - done in onUpdateTimer for consistency
    // m_frameCountRxLive++;

    const int  LINE_W = 130;
    QString    sepLine = QString(LINE_W, '-');

    QVector<QString> tok26, tok8;
    for (int i = 0; i < fields.fullFrame26.size(); ++i)
        tok26.append(QString("%1").arg((quint8)fields.fullFrame26.at(i), 2, 16, QChar('0')).toUpper());
    for (int i = 0; i < fields.extracted8.size(); ++i)
        tok8.append(QString("%1").arg((quint8)fields.extracted8.at(i), 2, 16, QChar('0')).toUpper());

    QString hex26line;
    for (int i = 0; i < tok26.size(); ++i)
    {
        hex26line += tok26[i];
        if (i < tok26.size() - 1) hex26line += "  ";
    }

    const int byteWidth = 4, tcOffset = 2;
    QString hex8line = QString(tcOffset * byteWidth, ' ');
    for (int i = 0; i < tok8.size(); ++i)
    {
        hex8line += tok8[i];
        if (i < tok8.size() - 1) hex8line += "  ";
    }

    QString tcHex;
    for (auto &t : tok8) tcHex += t;
    tcHex += "h";

    quint16 header = ((quint8)fields.fullFrame26.at(0) << 8) | (quint8)fields.fullFrame26.at(1);
    quint8  footer =  (quint8)fields.fullFrame26.at(fields.fullFrame26.size() - 1);

    quint8 healthByte =
            ((fields.tcRxbbMainRedundant & 1) << 4) |
            ((fields.adcIpAboveMin & 1) << 3) |
            ((fields.adcIpBelowMax & 1) << 2) |
            ((fields.carrierLock   & 1) << 1) |
            ((fields.dataLock      & 1) << 0);
    QString healthBin = QString("%1").arg(healthByte, 8, 2, QChar('0'));

    quint8 relayNibble =
            ((fields.rs422DriverMainBMU      & 1) << 0) |
            ((fields.rs422DriverRedundantBMU & 1) << 1) |
            ((fields.relayStatusDriverA      & 1) << 2) |
            ((fields.relayStatusDriverB      & 1) << 3);

    const int LBL = 35, VAL = 10;
    auto line  = [&](const QString &label, const QString &value)
    {
        return QString("%1 %2\n")
                .arg((label + "=").leftJustified(LBL))
                .arg(value.rightJustified(VAL));
    };
    auto lineA = [&](const QString &label, const QString &value, const QString &ann)
    {
        return QString("%1 %2 : %3\n")
                .arg((label + "=").leftJustified(LBL))
                .arg(value.rightJustified(VAL)).arg(ann);
    };
    auto lineI  = [&](const QString &label, qint64 value)
    {
        return line(label, QString::number(value));
    };
    auto lineIA = [&](const QString &label, qint64 value, const QString &ann)
    {
        return lineA(label, QString::number(value), ann);
    };
    auto lineInd = [&](const QString &label, const QString &value,
            const QString &ann = QString())
    {
        QString lbl = "    " + label + "=";
        if (ann.isEmpty())
            return QString("%1 %2\n")
                    .arg(lbl.leftJustified(LBL + 4)).arg(value.rightJustified(VAL));
        return QString("%1 %2 : %3\n")
                .arg(lbl.leftJustified(LBL + 4)).arg(value.rightJustified(VAL)).arg(ann);
    };

    QString blk;
    blk += sepLine + "\n";
    blk += QString("  RX LIVE  |  FRAME# %1  |  %2\n")
            .arg(m_frameCountRxLive, 6, 10, QChar('0'))
            .arg(QDateTime::currentDateTime().toString("yyyy-MM-dd  HH:mm:ss.zzz"));
    blk += sepLine + "\n";
    blk += "RECEIVED DATA [HEX]:\n";
    blk += hex26line + "\n\n";
    blk += QString("%1%2\n").arg("EXTRACTED TC [8 Bytes]:  ", -24).arg(hex8line.trimmed());
    blk += sepLine + "\n\n";
    blk += sepLine + "\n";
    blk += "RECEIVED HEALTH STATUS [DEC]:\n\n";
    blk += lineIA("HEADER", header,
                  QString("0x%1").arg(header, 4, 16, QChar('0')).toUpper() + " : 0D0Ah");
    blk += lineIA("FOOTER", footer,
                  QString("0x%1").arg(footer, 2, 16, QChar('0')).toUpper() + " : ABh");
    blk += "\n";
    blk += lineA("RS422_RELAY_STATUS", QString::number(relayNibble),
                 QString("RS422_DRIVER_MAINBMU=%1 RS422_DRIVER_REDUNDANTBMU=%2 RELAY_DRIVERA=%3 RELAY_DRIVERB=%4")
                 .arg(fields.rs422DriverMainBMU).arg(fields.rs422DriverRedundantBMU)
                 .arg(fields.relayStatusDriverA).arg(fields.relayStatusDriverB));
    blk += "\n";
    blk += lineI("FRAME_COUNTER", fields.frameCounter);
    blk += "\n";
    blk += lineI("FRAME_COUNTER_DIFFERENCE", fields.frameCounterDifference);
    blk += "\n";
    blk += lineA("CONTINGENCY_/_NORMAL_COMMAND",
                 QString("%1 %2").arg(fields.contingencyCommand).arg(fields.normalCommand),
                 fields.contingencyCommand ? "CONTINGENCY COMMAND" : "NORMAL COMMAND");
    blk += lineA("RETRANSMITTED_/_NEW_COMMAND",
                 QString("%1 %2").arg(fields.newCommand).arg(fields.normalCommand),
                 fields.newCommand ? "NEW_COMMAND" : "RETRANSMITTED_COMMAND");
    blk += "\n";
    blk += lineI("NORMAL_COMMAND_CNT",      fields.normalCommandCount);
    blk += lineI("CONTINGENCY_COMMAND_CNT", fields.contingencyCommandCount);
    blk += lineA("RECEIVED_TC_COMMAND", "", tcHex);
    blk += "\n";
    blk += lineA("HEALTH", QString::number(healthByte), healthBin + "b");
    blk += "\n";
    blk += lineInd("FROM_TCRXBB_MAIN_/_REDUNDANT",
                   QString::number(fields.tcRxbbMainRedundant),
                   fields.tcRxbbMainRedundant == 0 ? "MAIN TCRX(BB)" : "REDUNDANT TCRX(BB)");
    blk += "\n";
    blk += lineInd("ADC_IP_ABOVE_MIN", QString::number(fields.adcIpAboveMin),
                   fields.adcIpAboveMin ? "I/P SIGNAL PRESENT" : "I/P SIGNAL ABSENT");
    blk += lineInd("ADC_IP_ABOVE_MAX", QString::number(fields.adcIpBelowMax));
    blk += "\n";
    blk += lineInd("CARRIER_LOCKED", QString::number(fields.carrierLock),
                   fields.carrierLock ? "LOCKED" : "UNLOCKED");
    blk += lineInd("DATA_LOCKED", QString::number(fields.dataLock),
                   fields.dataLock ? "LOCKED" : "UNLOCKED");
    blk += "\n";
    blk += sepLine + "\n\n";

    // ✅ FIX: appendPlainText instead of setPlainText to preserve history
    m_rxLiveTextDisplay->appendPlainText(blk);

    QString dt = QDateTime::currentDateTime().toString("yyyy-MM-dd HH:mm:ss.zzz");
    m_csvRxLive->logRow({
                            "\"" + dt + "\"", hex26line, hex8line.trimmed(),
                            QString::number(fields.frameCounter),
                            QString::number(fields.frameCounterDifference),
                            QString::number(fields.rs422DriverMainBMU),
                            QString::number(fields.rs422DriverRedundantBMU),
                            QString::number(fields.relayStatusDriverA),
                            QString::number(fields.relayStatusDriverB),
                            QString::number(fields.dataLock),
                            QString::number(fields.carrierLock),
                            QString::number(fields.adcIpBelowMax),
                            QString::number(fields.adcIpAboveMin),
                            fields.tcRxbbMainRedundant == 0 ? "Main" : "Redundant",
                            QString::number(fields.normalCommandCount),
                            QString::number(fields.contingencyCommandCount),
                            QString::number(fields.newCommand),
                            QString::number(fields.normalCommand),
                            QString::number(fields.contingencyCommand)
                        });
}

// ═══════════════════════════════════════════════════════════
//  SIMULATOR
// ═══════════════════════════════════════════════════════════
void MainWindow::updateSimCommandTable()
{
    m_tableSimCommands->setRowCount(0);
    for (int i = 0; i < m_simCommandList.size(); ++i)
    {
        const Simulator::SimCommand &cmd = m_simCommandList.at(i);
        int row = m_tableSimCommands->rowCount();
        m_tableSimCommands->insertRow(row);
        m_tableSimCommands->setItem(row, 0, new QTableWidgetItem(QString::number(i + 1)));
        m_tableSimCommands->setItem(row, 1,
                                    new QTableWidgetItem(CommandManager::toHexString(cmd.payload8Bytes)));
        m_tableSimCommands->setItem(row, 2,
                                    new QTableWidgetItem(CommandManager::toHexString(cmd.fullFrame26Bytes)));
    }
    statusBar()->showMessage(QString("Simulator: %1 commands loaded").arg(m_simCommandList.size()), 2000);
}

void MainWindow::onSimLoadCommandsFromFile()
{
    QString fp = QFileDialog::getOpenFileName(this,
                                              "Load Simulator Commands", QDir::currentPath(),
                                              "Text Files (*.txt);;All Files (*)");
    if (fp.isEmpty()) return;

    QFile file(fp);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        QMessageBox::warning(this, "Load Error", "Cannot open file: " + fp);
        return;
    }
    m_simCommandList.clear();
    QTextStream in(&file);
    int loaded = 0;
    while (!in.atEnd()) {
        QString line = in.readLine().trimmed();
        if (line.isEmpty() || line.startsWith('#') || line.startsWith("//")) continue;
        QByteArray bytes = CommandManager::parseHexLine(line);
        Simulator::SimCommand cmd;
        if (bytes.size() == 8) {
            cmd.payload8Bytes    = bytes;
            cmd.fullFrame26Bytes = CommandManager::buildFrame(bytes);
            cmd.repeatCount = m_spnSimReps->value();
            cmd.label       = QString("CMD%1").arg(loaded + 1);
            m_simCommandList.append(cmd); loaded++;
        } else if (bytes.size() == 26) {
            cmd.fullFrame26Bytes = bytes;
            cmd.payload8Bytes    = CommandManager::extractCommand(bytes);
            cmd.repeatCount = m_spnSimReps->value();
            cmd.label       = QString("CMD%1").arg(loaded + 1);
            m_simCommandList.append(cmd); loaded++;
        }
    }
    file.close();
    updateSimCommandTable();
    QMessageBox::information(this, "Load Complete",
                             QString("Loaded %1 commands from file").arg(loaded));
}

void MainWindow::onSimAddCommand()
{
    QString input = QInputDialog::getText(this, "Add Simulator Command",
                                          "Enter 8-byte hex command (e.g., 08 00 00 FF 00 00 00 00):");
    if (input.isEmpty()) return;
    QByteArray bytes = CommandManager::parseHexLine(input);
    if (bytes.size() != 8) {
        QMessageBox::warning(this, "Invalid Command",
                             QString("Expected 8 bytes, got %1").arg(bytes.size()));
        return;
    }
    Simulator::SimCommand cmd;
    cmd.payload8Bytes    = bytes;
    cmd.fullFrame26Bytes = CommandManager::buildFrame(bytes);
    cmd.repeatCount = m_spnSimReps->value();
    cmd.label = QString("CMD%1").arg(m_simCommandList.size() + 1);
    m_simCommandList.append(cmd);
    updateSimCommandTable();
}

void MainWindow::onSimRemoveCommand()
{
    int row = m_tableSimCommands->currentRow();
    if (row >= 0 && row < m_simCommandList.size()) {
        m_simCommandList.removeAt(row);
        updateSimCommandTable();
    } else {
        QMessageBox::information(this, "No Selection", "Please select a command to remove");
    }
}

void MainWindow::onSimClearCommands()
{
    if (QMessageBox::question(this, "Clear All Commands",
                              "Remove all simulator commands?") == QMessageBox::Yes) {
        m_simCommandList.clear();
        updateSimCommandTable();
    }
}

void MainWindow::onSimGenerateCommands()
{
    int count = m_spnSimGenCount->value();
    m_simCommandList.clear();
    for (int i = 0; i < count; ++i) {
        QByteArray payload = CommandManager::generateCommands(1).first();
        Simulator::SimCommand cmd;
        cmd.payload8Bytes    = payload;
        cmd.fullFrame26Bytes = CommandManager::buildFrame(payload);
        cmd.repeatCount = m_spnSimReps->value();
        cmd.label       = QString("CMD%1").arg(i + 1);
        m_simCommandList.append(cmd);
    }
    updateSimCommandTable();
    QMessageBox::information(this, "Generate Complete",
                             QString("Generated %1 unique commands").arg(count));
}

void MainWindow::onSimSave8ByteFile()
{
    if (m_simCommandList.isEmpty()) {
        QMessageBox::warning(this, "No Commands", "No commands to save"); return;
    }
    QString fp = QFileDialog::getSaveFileName(this, "Save 8-Byte Commands",
                                              QDir::currentPath() + "/sim_commands_8byte.txt", "Text Files (*.txt)");
    if (fp.isEmpty()) return;
    QFile file(fp);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        QMessageBox::warning(this, "Save Error", "Cannot write to file"); return;
    }
    QTextStream out(&file);
    out << "# Simulator 8-Byte Commands - "
        << QDateTime::currentDateTime().toString("yyyy-MM-dd HH:mm:ss") << "\n"
        << "# Total: " << m_simCommandList.size() << "\n\n";
    for (const Simulator::SimCommand &cmd : m_simCommandList)
        out << CommandManager::toHexString(cmd.payload8Bytes) << "\n";
    file.close();
    QMessageBox::information(this, "Save Complete",
                             QString("Saved %1 commands (8-byte) to:\n%2").arg(m_simCommandList.size()).arg(fp));
}

void MainWindow::onSimSave26ByteFile()
{
    if (m_simCommandList.isEmpty()) {
        QMessageBox::warning(this, "No Commands", "No commands to save"); return;
    }
    QString fp = QFileDialog::getSaveFileName(this, "Save 26-Byte Frames",
                                              QDir::currentPath() + "/sim_frames_26byte.txt", "Text Files (*.txt)");
    if (fp.isEmpty()) return;
    QFile file(fp);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        QMessageBox::warning(this, "Save Error", "Cannot write to file"); return;
    }
    QTextStream out(&file);
    out << "# Simulator 26-Byte Frames - "
        << QDateTime::currentDateTime().toString("yyyy-MM-dd HH:mm:ss") << "\n"
        << "# Total: " << m_simCommandList.size() << "\n\n";
    for (const Simulator::SimCommand &cmd : m_simCommandList)
        out << CommandManager::toHexString(cmd.fullFrame26Bytes) << "\n";
    file.close();
    QMessageBox::information(this, "Save Complete",
                             QString("Saved %1 frames (26-byte) to:\n%2").arg(m_simCommandList.size()).arg(fp));
}

void MainWindow::onSimStart()
{
    if (!m_serial->isOpen()) {
        QMessageBox::warning(this, "Not Connected",
                             "Please connect to a serial port first."); return;
    }
    if (m_simCommandList.isEmpty()) {
        QMessageBox::warning(this, "No Commands",
                             "Please load or generate commands first."); return;
    }
    m_tableSimLog->setRowCount(0);
    m_progressSim->setValue(0);
    m_currentSimLoop = 1;
    for (int i = 0; i < m_simCommandList.size(); ++i)
        m_simCommandList[i].repeatCount = m_spnSimReps->value();
    m_simulator->setCommands(m_simCommandList);
    m_simulator->setMaxLoops(m_chkSimForever->isChecked() ? 0 : m_spnSimLoops->value());
    m_simulator->start();
    m_btnSimStart->setEnabled(false);
    m_btnSimStop->setEnabled(true);
    statusBar()->showMessage("Simulator started");
}

void MainWindow::onSimStop()
{
    m_simulator->stop();
    m_btnSimStart->setEnabled(true);
    m_btnSimStop->setEnabled(false);
    statusBar()->showMessage("Simulator stopped");
}

void MainWindow::onSimFrameSent(int loop, int cmdIndex, int rep,
                                const QByteArray &frame26)
{
    addSimLogEntry(loop, cmdIndex, rep, frame26, "SENT");
}

void MainWindow::addSimLogEntry(int loop, int cmdIndex, int rep,
                                const QByteArray &frame, const QString &status)
{
    // ✅ FIX: Enhanced table row management instead of hard stop
    limitTableRows(m_tableSimLog);

    QString dt  = QDateTime::currentDateTime().toString("yyyy-MM-dd HH:mm:ss.zzz");
    QString hex = CommandManager::toHexString(frame);
    int row = m_tableSimLog->rowCount();
    m_tableSimLog->insertRow(row);
    m_tableSimLog->setItem(row, 0, new QTableWidgetItem(dt));
    m_tableSimLog->setItem(row, 1, new QTableWidgetItem(QString::number(loop)));
    m_tableSimLog->setItem(row, 2, new QTableWidgetItem(QString::number(cmdIndex + 1)));
    m_tableSimLog->setItem(row, 3, new QTableWidgetItem(QString::number(rep + 1)));
    m_tableSimLog->setItem(row, 4, new QTableWidgetItem(hex));
    QTableWidgetItem *si = new QTableWidgetItem(status);
    si->setForeground(QColor("#00b894"));
    m_tableSimLog->setItem(row, 5, si);
    if (row % 50 == 0) m_tableSimLog->scrollToBottom();
}

void MainWindow::onSimLoopCompleted(int loop, int totalFrames, qint64 elapsedMs)
{
    double timeSec = elapsedMs / 1000.0;
    m_lblSimLoopTime->setText(QString("Loop Time: %1 s").arg(timeSec, 0, 'f', 3));
    if (timeSec >= 5.5 && timeSec <= 5.75)
        m_lblSimLoopTime->setStyleSheet("color:#00b894; border-color:#00b894; font-weight:bold;");
    else if (timeSec >= 5.0 && timeSec <= 6.0)
        m_lblSimLoopTime->setStyleSheet("color:#f39c12; border-color:#f39c12; font-weight:bold;");
    else
        m_lblSimLoopTime->setStyleSheet("color:#ff6b6b; border-color:#ff6b6b; font-weight:bold;");
    m_lblSimStatus->setText(
                QString("Loop %1 completed: %2 frames (%3 fps)").arg(loop).arg(totalFrames)
                .arg(totalFrames * 1000.0 / qMax(elapsedMs, (qint64)1), 0, 'f', 1));
}

void MainWindow::onSimAllCompleted(int totalLoops, int totalFrames, qint64)
{
    m_btnSimStart->setEnabled(true);
    m_btnSimStop->setEnabled(false);
    m_lblSimStatus->setText(
                QString("✅ Complete: %1 loops, %2 frames").arg(totalLoops).arg(totalFrames));
    m_lblSimCurrentLoop->setText(QString("✅ Completed %1 loops").arg(totalLoops));
    m_lblSimCurrentLoop->setStyleSheet("color:#00b894; border-color:#00b894; font-weight:bold;");
    m_progressSim->setValue(m_progressSim->maximum());
    QMessageBox::information(this, "Simulator Complete",
                             QString("Simulation finished!\n\nLoops: %1\nFrames: %2")
                             .arg(totalLoops).arg(totalFrames));
}

// ═══════════════════════════════════════════════════════════
//  ENHANCED OFFLINE COMPARE IMPLEMENTATIONS
// ═══════════════════════════════════════════════════════════

// ═══════════════════════════════════════════════════════════
//  ENHANCED OFFLINE COMPARE IMPLEMENTATIONS
// ═══════════════════════════════════════════════════════════

void MainWindow::checkSingleCompareReady()
{
    bool ready = !m_expectedFilePathSingle.isEmpty() && !m_receivedFilePathSingle.isEmpty();
    m_btnStartSingleCompare->setEnabled(ready);
}

void MainWindow::checkMultiCompareReady()
{
    bool ready = !m_expectedFilePathMulti.isEmpty() && !m_receivedFilePathsMulti.isEmpty();
    m_btnStartMultiCompare->setEnabled(ready);
}

void MainWindow::onStartSingleFileCompare()
{
    m_tableSingleResults->setRowCount(0);
    m_progressSingleCompare->setValue(0);
    m_btnStartSingleCompare->setEnabled(false);
    m_btnCancelAnyCompare->setEnabled(true);
    m_isMultiFileRunning = false;

    // Load files into DataCompare
    QString error;
    if (!m_dataCompare->loadExpectedCommands(m_expectedFilePathSingle, error)) {
        QMessageBox::warning(this, "Load Error", "Expected: " + error);
        m_btnStartSingleCompare->setEnabled(true);
        m_btnCancelAnyCompare->setEnabled(false);
        return;
    }

    if (!m_dataCompare->loadReceivedData(m_receivedFilePathSingle, error)) {
        QMessageBox::warning(this, "Load Error", "Received: " + error);
        m_btnStartSingleCompare->setEnabled(true);
        m_btnCancelAnyCompare->setEnabled(false);
        return;
    }

    // Set legacy variables for compatibility
    expectedfilename = m_expectedFilePathSingle;
    recvfilename = m_receivedFilePathSingle;

    QTimer::singleShot(100, [this]() { m_dataCompare->startCompare(); });
    statusBar()->showMessage("Starting single file compare...");
}

void MainWindow::onStartMultiFileCompare()
{
    m_tableMultiResults->setRowCount(0);
    m_progressMultiCompare->setValue(0);
    m_btnStartMultiCompare->setEnabled(false);
    m_btnCancelAnyCompare->setEnabled(true);
    m_isMultiFileRunning = false;

    // Load expected commands
    QString error;
    if (!m_dataCompare->loadExpectedCommands(m_expectedFilePathMulti, error)) {
        QMessageBox::warning(this, "Load Error", "Expected: " + error);
        m_btnStartMultiCompare->setEnabled(true);
        m_btnCancelAnyCompare->setEnabled(false);
        return;
    }

    if (m_receivedFilePathsMulti.size() == 1) {
        // ✅ Single file mode
        if (!m_dataCompare->loadReceivedData(m_receivedFilePathsMulti[0], error)) {
            QMessageBox::warning(this, "Load Error", error);
            m_btnStartMultiCompare->setEnabled(true);
            m_btnCancelAnyCompare->setEnabled(false);
            return;
        }
        recvfilename = m_receivedFilePathsMulti[0];

    } else if (m_receivedFilePathsMulti.size() >= 2) {
        // ✅ Dual file mode (original logic)
        if (!m_dataCompare->loadReceivedData1(m_receivedFilePathsMulti[0], error)) {
            QMessageBox::warning(this, "Load Error", "File 1: " + error);
            m_btnStartMultiCompare->setEnabled(true);
            m_btnCancelAnyCompare->setEnabled(false);
            return;
        }

        if (!m_dataCompare->loadReceivedData2(m_receivedFilePathsMulti[1], error)) {
            QMessageBox::warning(this, "Load Error", "File 2: " + error);
            m_btnStartMultiCompare->setEnabled(true);
            m_btnCancelAnyCompare->setEnabled(false);
            return;
        }

        recvfilename = m_receivedFilePathsMulti[0];
        recvfilename2 = m_receivedFilePathsMulti[1];

        if (m_receivedFilePathsMulti.size() > 2) {
            statusBar()->showMessage(QString("Comparing first 2 of %1 files").arg(m_receivedFilePathsMulti.size()));
        }
    }

    expectedfilename = m_expectedFilePathMulti;
    statusBar()->showMessage("Starting multi-file compare...");

    QTimer::singleShot(100, [this]() {
        m_dataCompare->startCompare();
    });
}

void MainWindow::processNextMultiFile()
{
    if (!m_isMultiFileRunning || m_currentMultiFileIndex >= m_receivedFilePathsMulti.size()) {
        // All files processed - completion logic
        m_btnStartMultiCompare->setEnabled(true);
        m_btnCancelAnyCompare->setEnabled(false);
        m_btnSaveAnyCompareLog->setEnabled(true);
        m_isMultiFileRunning = false;
        m_progressMultiCompare->setValue(100);

        int totalFiles = m_receivedFilePathsMulti.size();
        int totalLoops = m_tableMultiResults->rowCount();

        // Count pass/fail across all files
        int passCount = 0, failCount = 0;
        for (int i = 0; i < m_tableMultiResults->rowCount(); ++i) {
            QTableWidgetItem *statusItem = m_tableMultiResults->item(i, 6);
            if (statusItem && statusItem->text() == "PASS") {
                passCount++;
            } else {
                failCount++;
            }
        }

        statusBar()->showMessage(QString("Multi-file compare completed: %1 files, %2 loops").arg(totalFiles).arg(totalLoops));

        QString summaryMsg = QString("Multi-File Compare Complete!\n\nFiles Processed: %1\nTotal Loops: %2\nPassed Loops: %3\nFailed Loops: %4\nSuccess Rate: %5%")
                            .arg(totalFiles)
                            .arg(totalLoops)
                            .arg(passCount)
                            .arg(failCount)
                            .arg(totalLoops > 0 ? (passCount * 100.0 / totalLoops) : 0, 0, 'f', 1);

        QMessageBox::information(this, "Multi-File Compare Complete", summaryMsg);
        return;
    }

    QString filePath = m_receivedFilePathsMulti.at(m_currentMultiFileIndex);
    QString fileName = QFileInfo(filePath).fileName();

    // ✅ FIX: Set the current processing file name correctly
    m_currentProcessingFileName = fileName;

    m_lblCompareStatus->setText(QString("Processing file %1/%2: %3")
                               .arg(m_currentMultiFileIndex + 1)
                               .arg(m_receivedFilePathsMulti.size())
                               .arg(fileName));

    QString error;
    // ✅ FIX: Load only this file (single file comparison mode)
    if (m_dataCompare->loadReceivedData(filePath, error)) {
        // Clear any previous received data 2 to ensure single file mode
        m_dataCompare->clearReceivedData2();  // You may need to add this method to DataCompare

        recvfilename = filePath;

        // Start single file comparison
        QTimer::singleShot(100, [this]() {
            m_dataCompare->startCompare();
        });
    } else {
        QMessageBox::warning(this, "File Error", QString("Cannot load %1:\n%2").arg(fileName).arg(error));
        // Skip to next file
        m_currentMultiFileIndex++;
        QTimer::singleShot(100, [this]() { processNextMultiFile(); });
    }
}

void MainWindow::onDataCompareLoopFound(int loopNum, int matchedBoth, int matchedFile1Only,
                                        int matchedFile2Only, int missedBoth, int totalExpected)
{
    int currentTab = m_offlineCompareTabWidget->currentIndex();

    if (currentTab == 0) {
        // ═══════════════════════════════════════════════════════
        //  SINGLE FILE MODE
        // ═══════════════════════════════════════════════════════
        int actualMatched = matchedFile1Only;

        int row = m_tableSingleResults->rowCount();
        m_tableSingleResults->insertRow(row);

        m_tableSingleResults->setItem(row, 0, new QTableWidgetItem(QString::number(loopNum)));
        m_tableSingleResults->setItem(row, 1, new QTableWidgetItem(QString::number(actualMatched)));
        m_tableSingleResults->setItem(row, 2, new QTableWidgetItem(QString::number(totalExpected)));
        m_tableSingleResults->setItem(row, 3, new QTableWidgetItem(QString::number(missedBoth)));

        QString details = (missedBoth == 0) ? "All commands found" : QString("%1 commands missed").arg(missedBoth);
        QTableWidgetItem *detailItem = new QTableWidgetItem(details);
        detailItem->setForeground((missedBoth == 0) ? QColor("#00b894") : QColor("#ff6b6b"));
        m_tableSingleResults->setItem(row, 4, detailItem);

        QString status = (missedBoth == 0) ? "PASS" : "FAIL";
        QTableWidgetItem *statusItem = new QTableWidgetItem(status);
        statusItem->setForeground(status == "PASS" ? QColor("#00b894") : QColor("#ff6b6b"));
        m_tableSingleResults->setItem(row, 5, statusItem);

        m_tableSingleResults->scrollToBottom();

    } else {
        // ═══════════════════════════════════════════════════════
        //  MULTI FILE MODE - MERGED COMPARISON (OLD LOGIC)
        // ═══════════════════════════════════════════════════════

        // ✅ FIX: Calculate total matched across all files
        // In dual-file mode: command is found if it's in ANY file
        int totalMatchedAnyFile = matchedBoth + matchedFile1Only + matchedFile2Only;

        int row = m_tableMultiResults->rowCount();
        m_tableMultiResults->insertRow(row);

        // Show merged file info
        QString fileInfo;
        if (m_receivedFilePathsMulti.size() == 1) {
            fileInfo = QFileInfo(m_receivedFilePathsMulti[0]).fileName();
        } else if (m_receivedFilePathsMulti.size() == 2) {
            fileInfo = QString("%1 + %2")
                      .arg(QFileInfo(m_receivedFilePathsMulti[0]).fileName())
                      .arg(QFileInfo(m_receivedFilePathsMulti[1]).fileName());
        } else {
            fileInfo = QString("%1 files merged").arg(m_receivedFilePathsMulti.size());
        }

        m_tableMultiResults->setItem(row, 0, new QTableWidgetItem(fileInfo));
        m_tableMultiResults->setItem(row, 1, new QTableWidgetItem(QString::number(loopNum)));
        m_tableMultiResults->setItem(row, 2, new QTableWidgetItem(QString::number(totalMatchedAnyFile)));
        m_tableMultiResults->setItem(row, 3, new QTableWidgetItem(QString::number(totalExpected)));
        m_tableMultiResults->setItem(row, 4, new QTableWidgetItem(QString::number(missedBoth)));

        // ✅ FIX: Show detailed breakdown for multi-file
        QString details;
        QColor detailColor;
        if (missedBoth == 0) {
            details = "ALL MATCHED";
            detailColor = QColor("#00b894");
        } else {
            QStringList breakdown;
            if (matchedBoth > 0) breakdown << QString("Both:%1").arg(matchedBoth);
            if (matchedFile1Only > 0) breakdown << QString("File1:%1").arg(matchedFile1Only);
            if (matchedFile2Only > 0) breakdown << QString("File2:%1").arg(matchedFile2Only);
            if (missedBoth > 0) breakdown << QString("Missing:%1").arg(missedBoth);

            details = breakdown.join(" | ");
            detailColor = QColor("#f39c12");  // Orange for detailed info
        }

        QTableWidgetItem *detailItem = new QTableWidgetItem(details);
        detailItem->setForeground(detailColor);
        detailItem->setToolTip(QString("Found in both files: %1\nFound only in file 1: %2\nFound only in file 2: %3\nMissed in both: %4")
                              .arg(matchedBoth).arg(matchedFile1Only).arg(matchedFile2Only).arg(missedBoth));
        m_tableMultiResults->setItem(row, 5, detailItem);

        // ✅ FIX: PASS if ALL commands found in ANY file (old logic)
        QString status = (missedBoth == 0) ? "PASS" : "FAIL";
        QTableWidgetItem *statusItem = new QTableWidgetItem(status);
        statusItem->setForeground(status == "PASS" ? QColor("#00b894") : QColor("#ff6b6b"));
        m_tableMultiResults->setItem(row, 6, statusItem);

        m_tableMultiResults->scrollToBottom();
    }
}

void MainWindow::onSaveEnhancedCompareLog()
{
    int currentTab = m_offlineCompareTabWidget->currentIndex();
    QTableWidget *table = (currentTab == 0) ? m_tableSingleResults : m_tableMultiResults;
    QString defaultName = (currentTab == 0) ? "single_compare_results" : "multi_compare_results";

    if (table->rowCount() == 0) {
        QMessageBox::information(this, "No Data", "No results to save");
        return;
    }

    QString fp = QFileDialog::getSaveFileName(this, "Save Compare Results",
                                              QDir::currentPath() + "/" + defaultName + "_" +
                                              QDateTime::currentDateTime().toString("yyyyMMdd_HHmmss") + ".csv",
                                              "CSV Files (*.csv);;Text Files (*.txt)");
    if (fp.isEmpty()) return;

    QFile file(fp);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        QMessageBox::warning(this, "Save Error", "Cannot write to file");
        return;
    }

    QTextStream out(&file);

    // Write header
    out << "# " << (currentTab == 0 ? "Single" : "Multiple") << " File Compare Results\n";
    out << "# Generated: " << QDateTime::currentDateTime().toString("yyyy-MM-dd HH:mm:ss") << "\n";
    out << "# Expected File: " << (currentTab == 0 ? m_expectedFilePathSingle : m_expectedFilePathMulti) << "\n";
    if (currentTab == 0) {
        out << "# Received File: " << m_receivedFilePathSingle << "\n";
    } else {
        out << "# Received Files: " << m_receivedFilePathsMulti.size() << " files\n";
    }
    out << "\n";

    // Write column headers
    for (int c = 0; c < table->columnCount(); ++c) {
        out << "\"" << table->horizontalHeaderItem(c)->text() << "\"";
        if (c < table->columnCount() - 1) out << ",";
    }
    out << "\n";

    // Write data
    for (int r = 0; r < table->rowCount(); ++r) {
        for (int c = 0; c < table->columnCount(); ++c) {
            QTableWidgetItem *item = table->item(r, c);
            if (item) out << "\"" << item->text() << "\"";
            if (c < table->columnCount() - 1) out << ",";
        }
        out << "\n";
    }

    file.close();
    QMessageBox::information(this, "Save Complete",
                             QString("Saved %1 results to:\n%2").arg(table->rowCount()).arg(fp));
}
void MainWindow::onSingleFileLoopFound(int loopNum, int matched, int total, int extras, int missed)
{
    int row = m_tableSingleResults->rowCount();
    m_tableSingleResults->insertRow(row);

    m_tableSingleResults->setItem(row, 0, new QTableWidgetItem(QString::number(loopNum)));
    m_tableSingleResults->setItem(row, 1, new QTableWidgetItem(QString::number(matched)));
    m_tableSingleResults->setItem(row, 2, new QTableWidgetItem(QString::number(total)));
    m_tableSingleResults->setItem(row, 3, new QTableWidgetItem(QString::number(missed)));
    m_tableSingleResults->setItem(row, 4, new QTableWidgetItem(QString::number(extras)));

    QString status = (matched == total && extras == 0) ? "PASS" : "FAIL";
    QTableWidgetItem *statusItem = new QTableWidgetItem(status);
    statusItem->setForeground(status == "PASS" ? QColor("#00b894") : QColor("#ff6b6b"));
    m_tableSingleResults->setItem(row, 5, statusItem);

    m_tableSingleResults->scrollToBottom();
}

void MainWindow::onMultiFileLoopFound(const QString &fileName, int loopNum, int matched, int total, int extras, int missed)
{
    int row = m_tableMultiResults->rowCount();
    m_tableMultiResults->insertRow(row);

    m_tableMultiResults->setItem(row, 0, new QTableWidgetItem(fileName));
    m_tableMultiResults->setItem(row, 1, new QTableWidgetItem(QString::number(loopNum)));
    m_tableMultiResults->setItem(row, 2, new QTableWidgetItem(QString::number(matched)));
    m_tableMultiResults->setItem(row, 3, new QTableWidgetItem(QString::number(total)));
    m_tableMultiResults->setItem(row, 4, new QTableWidgetItem(QString::number(missed)));
    m_tableMultiResults->setItem(row, 5, new QTableWidgetItem(QString::number(extras)));

    QString status = (matched == total && extras == 0) ? "PASS" : "FAIL";
    QTableWidgetItem *statusItem = new QTableWidgetItem(status);
    statusItem->setForeground(status == "PASS" ? QColor("#00b894") : QColor("#ff6b6b"));
    m_tableMultiResults->setItem(row, 6, statusItem);

    m_tableMultiResults->scrollToBottom();
}


// ═══════════════════════════════════════════════════════════
//  TAB 7 - FRAME COUNTER IMPLEMENTATIONS
// ═══════════════════════════════════════════════════════════
void MainWindow::onLoadFrameCounterFile()
{
    QString fp = QFileDialog::getOpenFileName(this, "Load Frame Counter Data",
                                              QDir::currentPath(), "Text Files (*.txt);;All Files (*)");
    if (!fp.isEmpty()) 
    {
        m_lblFrameCounterFile->setText(QFileInfo(fp).fileName());
        m_lblFrameCounterFile->setStyleSheet("color:#00b894; font-weight:bold; padding:4px; border:1px solid #00b894;");
        m_btnStartFrameCounter->setEnabled(true);
        statusBar()->showMessage("Frame counter file loaded: " + QFileInfo(fp).fileName(), 3000);
    }
}

void MainWindow::onStartFrameCounter()
{
    
    m_lblFrameCounterFile->text();
    // TODO: Implement frame counter logic
    m_btnStartFrameCounter->setEnabled(false);
    m_btnStopFrameCounter->setEnabled(true);
    m_btnSaveFrameCounterLog->setEnabled(true);
    m_progressFrameCounter->setValue(0);
    m_tableFrameCounterResults->setRowCount(0);

    // Placeholder implementation
    statusBar()->showMessage("Frame counter analysis started...");

    // Add some dummy data for demonstration
    for (int i = 0; i < 10; ++i) {
        int row = m_tableFrameCounterResults->rowCount();
        m_tableFrameCounterResults->insertRow(row);
        m_tableFrameCounterResults->setItem(row, 0, new QTableWidgetItem(QString::number(i + 1)));
        m_tableFrameCounterResults->setItem(row, 1, new QTableWidgetItem(QString::number(1000 + i)));
        m_tableFrameCounterResults->setItem(row, 2, new QTableWidgetItem(QString::number(i == 0 ? 0 : 1)));
        m_tableFrameCounterResults->setItem(row, 3, new QTableWidgetItem("OK"));
    }

    m_progressFrameCounter->setValue(100);
    statusBar()->showMessage("Frame counter analysis completed", 3000);
}

void MainWindow::onStopFrameCounter()
{
    m_btnStartFrameCounter->setEnabled(true);
    m_btnStopFrameCounter->setEnabled(false);
    statusBar()->showMessage("Frame counter stopped");
}

void MainWindow::onSaveFrameCounterLog()
{
    if (m_tableFrameCounterResults->rowCount() == 0) {
        QMessageBox::information(this, "No Data", "No frame counter data to save");
        return;
    }

    QString fp = QFileDialog::getSaveFileName(this, "Save Frame Counter Log",
                                              QDir::currentPath() + "/frame_counter_" +
                                              QDateTime::currentDateTime().toString("yyyyMMdd_HHmmss") + ".csv",
                                              "CSV Files (*.csv);;Text Files (*.txt)");
    if (fp.isEmpty()) return;

    QFile file(fp);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        QMessageBox::warning(this, "Save Error", "Cannot write to file");
        return;
    }

    QTextStream out(&file);
    out << "# Frame Counter Analysis Results\n";
    out << "# Generated: " << QDateTime::currentDateTime().toString("yyyy-MM-dd HH:mm:ss") << "\n\n";

    // Write headers
    for (int c = 0; c < m_tableFrameCounterResults->columnCount(); ++c) {
        out << "\"" << m_tableFrameCounterResults->horizontalHeaderItem(c)->text() << "\"";
        if (c < m_tableFrameCounterResults->columnCount() - 1) out << ",";
    }
    out << "\n";

    // Write data
    for (int r = 0; r < m_tableFrameCounterResults->rowCount(); ++r) {
        for (int c = 0; c < m_tableFrameCounterResults->columnCount(); ++c) {
            QTableWidgetItem *item = m_tableFrameCounterResults->item(r, c);
            if (item) out << "\"" << item->text() << "\"";
            if (c < m_tableFrameCounterResults->columnCount() - 1) out << ",";
        }
        out << "\n";
    }

    file.close();
    QMessageBox::information(this, "Save Complete",
                             QString("Saved frame counter results to:\n%1").arg(fp));
}

