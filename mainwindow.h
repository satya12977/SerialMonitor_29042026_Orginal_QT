#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include <QMainWindow>
#include <QTabWidget>
#include <QTableWidget>
#include <QComboBox>
#include <QPushButton>
#include <QLabel>
#include <QSpinBox>
#include <QGroupBox>
#include <QRadioButton>
#include <QCheckBox>
#include <QProgressBar>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QGridLayout>
#include <QStatusBar>
#include <QTimer>
#include <QElapsedTimer>
#include <QFileDialog>
#include <QMessageBox>
#include <QSplitter>
#include <QDir>
#include <QTextStream>
#include <QThread>
#include <QDebug>
#include <QScrollArea>
#include <QPlainTextEdit>
#include <QListWidget>

#include "toggleswitch.h"

#include "serialhandler.h"
#include "commandmanager.h"
#include "rxcompareengine.h"
#include "simulator.h"
#include "csvlogger.h"
#include "datacompare.h"
#include "rxdataparser.h"

struct RxDataFields;

class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow();

public slots:
    void testPreprocessing();

private slots:
    // Serial
    void onConnectClicked();
    void onDisconnectClicked();
    void onRefreshPorts();

    // Frame handling - single handler routes to all active monitors
    void onFrameReceived(const QByteArray &frame);

    // Global Start/Stop — ONLY entry point for starting/stopping all monitors
    void onGlobalStart();
    void onGlobalStop();

    // Commands (Tab 3)
    void onLoadCommandsFromFile();
    void onAddCommand();
    void onRemoveCommand();
    void onClearCommands();
    void onSaveCommandsToFile();
    void onGenerateCommands();
    void onGenerateToFile();

    // RxCompare results
    void onRxLoopCompleted(const RxCompareResult &result);
    void onRxFrameProcessed(const QByteArray &frame26,
                            const QByteArray &extracted8,
                            int cmdIndex, bool isMatch, bool isSkipped);

    // Clear / Save per tab (no individual start/stop — global only)
    void onClear26Monitor();
    void onSave26Log();
    void onClear8Monitor();
    void onSave8Log();
    void onClearRxCompare();
    void onSaveRxCompareLog();
    void onClearRxLive();
    void onSaveRxLiveLog();

    // Simulator
    void onSimStart();
    void onSimStop();
    void onSimFrameSent(int loop, int cmdIndex,
                        int rep, const QByteArray &frame26);
    void onSimLoopCompleted(int loop, int totalFrames, qint64 elapsedMs);
    void onSimAllCompleted(int totalLoops, int totalFrames, qint64 totalMs);
    void onSimLoadCommandsFromFile();
    void onSimAddCommand();
    void onSimRemoveCommand();
    void onSimClearCommands();
    void onSimGenerateCommands();
    void onSimSave8ByteFile();
    void onSimSave26ByteFile();
    void updateSimCommandTable();

    // Enhanced Offline Compare
    void onStartSingleFileCompare();
    void onStartMultiFileCompare();
    void onSaveEnhancedCompareLog();
    void checkSingleCompareReady();
    void checkMultiCompareReady();
    void onSingleFileLoopFound(int loopNum, int matched, int total, int extras, int missed);
    void onMultiFileLoopFound(const QString &fileName, int loopNum, int matched, int total, int extras, int missed);

    // Tab 7 - Frame Counter
    void onLoadFrameCounterFile();
    void onStartFrameCounter();
    void onStopFrameCounter();
    void onSaveFrameCounterLog();

    // Tab switch
    void onTabChanged(int index);

    // UI update timer — drains pending queues every 50 ms
    void onUpdateTimer();



    // Update the slot declaration in mainwindow.h
    void onDataCompareLoopFound(int loopNum, int matchedBoth, int matchedFile1Only,
                               int matchedFile2Only, int missedBoth, int totalExpected);

    void processNextMultiFile();
    void updateSingleFileDetailedResults(const CompareResult &result);

private:
    // ── Internal start/stop — called only by onGlobalStart/Stop ──
    void startAll();
    void stopAll();
    void start26Monitor();
    void stop26Monitor();
    void start8Monitor();
    void stop8Monitor();
    void startRxCompare();
    void stopRxCompare();
    void startRxLive();
    void stopRxLive();

    void setupUI();
    void setupConnections();
    void updatePortStatus(bool connected);
    void updateGlobalStartStop();

    void addLogEntry26(const QByteArray &frame, const QString &status);
    void addLogEntry8(const QByteArray &extracted,
                      const QByteArray &fullFrame, const QString &status);
    void addRxCompareEntry(const RxCompareResult &result);
    void addSimLogEntry(int loop, int cmdIndex, int rep,
                        const QByteArray &frame, const QString &status);
    void addRxLiveEntry(const RxDataFields &fields);

    // Enhanced table row management
    void limitTableRows(QTableWidget *table, int maxRows = 2000, int removeCount = 200);

    // Multi-file processing helper
    void processNextMultiFile(int fileIndex);

    // ── Global controls ────────────────────────────────────
    QPushButton *m_btnGlobalStart;
    QPushButton *m_btnGlobalStop;
    QLabel      *m_lblGlobalStatus;

    // ── Connection panel ───────────────────────────────────
    QComboBox   *m_cmbPort;
    QComboBox   *m_cmbBaud;
    QPushButton *m_btnConnect;
    QPushButton *m_btnDisconnect;
    QPushButton *m_btnRefresh;
    QLabel      *m_lblPortStatus;

    // ── Tab Widget ─────────────────────────────────────────
    QTabWidget  *m_tabWidget;

    // Tab 1: 26-Byte Monitor (no Start/Stop — global only)
    QTableWidget *m_table26;
    QPushButton  *m_btnClear26;
    QPushButton  *m_btnSave26;
    QLabel       *m_lblStatus26;

    // Tab 2: 8-Byte Monitor
    QTableWidget *m_table8;
    QPushButton  *m_btnClear8;
    QPushButton  *m_btnSave8;
    QLabel       *m_lblStatus8;

    // Tab 3: RxCompare + Commands
    QSplitter    *m_rxCompareSplitter;
    QTableWidget *m_tableCommands;
    QPushButton  *m_btnLoadFile;
    QPushButton  *m_btnAddCmd;
    QPushButton  *m_btnRemoveCmd;
    QPushButton  *m_btnClearCmds;
    QPushButton  *m_btnSaveCmds;
    QPushButton  *m_btnGenCmds;
    QSpinBox     *m_spnGenCount;
    QPushButton  *m_btnGenToFile;
    QSpinBox     *m_spnGenFileCount;
    QTableWidget *m_tableCompare;
    QLabel       *m_lblCompareResult;
    QSpinBox     *m_spnMinRep;
    QSpinBox     *m_spnMaxRep;
    QPushButton  *m_btnClearCompare;
    QPushButton  *m_btnSaveCompare;
    QLabel       *m_lblCompareStatus;

    // Tab 4: RX Data Live
    QPlainTextEdit *m_rxLiveTextDisplay;
    QPushButton  *m_btnClearRxLive;
    QPushButton  *m_btnSaveRxLiveLog;
    QLabel       *m_lblRxLiveStatus;
    QLabel       *m_lblRxLiveCount;

    // Tab 5: Simulator
    QTableWidget *m_tableSimCommands;
    QPushButton  *m_btnSimLoadFile;
    QPushButton  *m_btnSimAddCmd;
    QPushButton  *m_btnSimRemoveCmd;
    QPushButton  *m_btnSimClearCmds;
    QSpinBox     *m_spnSimGenCount;
    QPushButton  *m_btnSimGenerate;
    QPushButton  *m_btnSimSave8Byte;
    QPushButton  *m_btnSimSave26Byte;
    QPushButton  *m_btnSimStart;
    QPushButton  *m_btnSimStop;
    QSpinBox     *m_spnSimLoops;
    QSpinBox     *m_spnSimReps;
    QCheckBox    *m_chkSimForever;
    QTableWidget *m_tableSimLog;
    QProgressBar *m_progressSim;
    QLabel       *m_lblSimStatus;
    QLabel       *m_lblSimLoopTime;
    QLabel       *m_lblSimCurrentLoop;

    // Tab 6: Enhanced Offline Compare (Single + Multi File)
    QTabWidget   *m_offlineCompareTabWidget;   // Sub-tabs for Single/Multi mode

    // Single File Compare
    QWidget      *m_singleCompareWidget;
    QPushButton  *m_btnLoadExpectedSingle;
    QPushButton  *m_btnLoadReceivedSingle;
    QPushButton  *m_btnStartSingleCompare;
    QLabel       *m_lblExpectedFileSingle;
    QLabel       *m_lblReceivedFileSingle;
    QProgressBar *m_progressSingleCompare;
    QTableWidget *m_tableSingleResults;

    // Multiple File Compare
    QWidget      *m_multiCompareWidget;
    QPushButton  *m_btnLoadExpectedMulti;
    QPushButton  *m_btnAddReceivedFile;
    QPushButton  *m_btnRemoveReceivedFile;
    QPushButton  *m_btnClearReceivedFiles;
    QPushButton  *m_btnStartMultiCompare;
    QLabel       *m_lblExpectedFileMulti;
    QListWidget  *m_listReceivedFiles;        // List of received files
    QProgressBar *m_progressMultiCompare;
    QTableWidget *m_tableMultiResults;

    // Common controls
    QPushButton  *m_btnCancelAnyCompare;
    QPushButton  *m_btnSaveAnyCompareLog;

    // Data storage
    QString              m_expectedFilePathSingle;
    QString              m_receivedFilePathSingle;
    QString              m_expectedFilePathMulti;
    QStringList          m_receivedFilePathsMulti;
    bool                 m_isMultiFileRunning;
    int                  m_currentMultiFileIndex;

    // Keep original variables for compatibility
    QString expectedfilename;
    QString recvfilename;
    QString recvfilename2;

    // Tab 7: Frame Counter
    QPushButton  *m_btnLoadFrameCounterFile;
    QPushButton  *m_btnStartFrameCounter;
    QPushButton  *m_btnStopFrameCounter;
    QPushButton  *m_btnSaveFrameCounterLog;
    QLabel       *m_lblFrameCounterFile;
    QProgressBar *m_progressFrameCounter;
    QTableWidget *m_tableFrameCounterResults;

    // ── Core components ────────────────────────────────────
    SerialHandler   *m_serial;
    CommandManager  *m_cmdManager;
    RxCompareEngine *m_rxCompare;
    Simulator       *m_simulator;
    DataCompare     *m_dataCompare;

    // ── CSV Loggers ────────────────────────────────────────
    CsvLogger   *m_csv26;
    CsvLogger   *m_csv8;
    CsvLogger   *m_csvRxLive;

    QFile       *m_rxCompareCustomCsv;
    QTextStream *m_rxCompareCsvStream;

    // ── State flags ────────────────────────────────────────
    bool m_is26Running;
    bool m_is8Running;
    bool m_isRxCompareRunning;
    bool m_rxLiveRunning;

    // ── Frame counters ─────────────────────────────────────
    int m_frameCount26;
    int m_frameCount8;
    int m_frameCountRxCompare;
    int m_frameCountRxLive;

    // ── Elapsed timers ─────────────────────────────────────
    QElapsedTimer m_timer26;
    QElapsedTimer m_timer8;
    QElapsedTimer m_timerRxCompare;
    QElapsedTimer m_timerRxLive;

    // ── Pending frame queues ───────────────────────────────
    QList<QByteArray> m_pending26;
    QList<QByteArray> m_pending8;
    QList<QByteArray> m_pendingRxLive;

    // ── UI update timer ────────────────────────────────────
    QTimer *m_uiUpdateTimer;

    // ── CSV flush timer — forces disk write every 500 ms ──
    QTimer *m_csvFlushTimer;

    // ── Simulator state ────────────────────────────────────
    QList<Simulator::SimCommand> m_simCommandList;
    int m_currentSimLoop;



    // ── Repetition control ─────────────────────────────────
    ToggleSwitch *m_switchRepeat26;
    ToggleSwitch *m_switchRepeat8;

    // Last seen frames for duplicate detection
    QByteArray m_lastFrame26;
    QByteArray m_lastFrame8;

    RxDataParser m_rxDataParser;

    // Enhanced tracking for multi-file mode
    QString m_currentProcessingFileName;
    QMap<QString, QList<LoopResult>> m_multiFileResults;  // Store results by filename
};

#endif // MAINWINDOW_H
