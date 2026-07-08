#include "main_window.hpp"

#include <algorithm>

#include <QAction>
#include <QApplication>
#include <QComboBox>
#include <QDateEdit>
#include <QDesktopServices>
#include <QFileDialog>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QIntValidator>
#include <QLabel>
#include <QLineEdit>
#include <QMenuBar>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QProgressDialog>
#include <QPushButton>
#include <QRegularExpression>
#include <QRegularExpressionValidator>
#include <QStackedWidget>
#include <QTreeWidget>
#include <QUrl>
#include <QVBoxLayout>

#include "epson_print_conf/discovery.hpp"
#include "epson_print_conf/escp2.hpp"
#include "epson_print_conf/util.hpp"
#include "function_task.hpp"

namespace epson::gui {
namespace {

const QString kNoConfError =
    " Please select a printer model and a valid IP address,"
    " or press 'Detect Printers'.\n";

bool isValidIp(const QString& ip) {
    const QRegularExpression re(
        R"(^((25[0-5]|2[0-4]\d|[01]?\d?\d)\.){3}(25[0-5]|2[0-4]\d|[01]?\d?\d)$)");
    return re.match(ip).hasMatch();
}

void addJsonToTree(QTreeWidgetItem* parent, const nlohmann::json& node);

QString jsonScalarText(const nlohmann::json& node) {
    if (node.is_string()) {
        return QString::fromStdString(node.get<std::string>());
    }
    if (node.is_boolean()) {
        return node.get<bool>() ? "true" : "false";
    }
    if (node.is_number_integer()) {
        return QString::number(node.get<long long>());
    }
    if (node.is_number_float()) {
        return QString::number(node.get<double>());
    }
    if (node.is_null()) {
        return "null";
    }
    return QString::fromStdString(node.dump());
}

void addJsonChild(QTreeWidgetItem* parent, const QString& key, const nlohmann::json& value) {
    if (value.is_object() || value.is_array()) {
        auto* item = new QTreeWidgetItem(parent);
        item->setText(0, key);
        addJsonToTree(item, value);
    } else {
        auto* item = new QTreeWidgetItem(parent);
        item->setText(0, key);
        item->setText(1, jsonScalarText(value));
    }
}

void addJsonToTree(QTreeWidgetItem* parent, const nlohmann::json& node) {
    if (node.is_object()) {
        for (auto it = node.begin(); it != node.end(); ++it) {
            addJsonChild(parent, QString::fromStdString(it.key()), it.value());
        }
    } else if (node.is_array()) {
        int index = 0;
        for (const auto& element : node) {
            addJsonChild(parent, QString("[%1]").arg(index++), element);
        }
    } else {
        parent->setText(1, jsonScalarText(node));
    }
}

}  // namespace

MainWindow::MainWindow(PrinterConfigDatabase db, QWidget* parent)
    : QMainWindow(parent), db_(std::move(db)) {
    setWindowTitle("Epson Printer Configuration Tool");
    setCentralWidget(buildCentral());
    resize(900, 700);

    auto* fileMenu = menuBar()->addMenu("&File");
    fileMenu->addAction("Load configuration JSON...", this, &MainWindow::onLoadConfig);
    fileMenu->addSeparator();
    fileMenu->addAction("Quit", this, &QWidget::close);

    auto* helpMenu = menuBar()->addMenu("&Help");
    helpMenu->addAction("Show printer parameters of the selected model",
                        this, &MainWindow::onShowPrinterParams);
    helpMenu->addAction("Program Information", this, &MainWindow::onAbout);

    onModelOrIpChanged();
}

QWidget* MainWindow::buildCentral() {
    auto* central = new QWidget(this);
    auto* root = new QVBoxLayout(central);

    // Model + IP row
    auto* topRow = new QHBoxLayout();

    auto* modelGroup = new QGroupBox("Printer Model", central);
    auto* modelLayout = new QHBoxLayout(modelGroup);
    modelLayout->addWidget(new QLabel("Model:", modelGroup));
    modelCombo_ = new QComboBox(modelGroup);
    modelCombo_->setEditable(false);
    for (const auto& model : db_.valid_models()) {
        modelCombo_->addItem(QString::fromStdString(model));
    }
    modelCombo_->setCurrentIndex(-1);
    modelLayout->addWidget(modelCombo_, 1);
    topRow->addWidget(modelGroup, 1);

    auto* ipGroup = new QGroupBox("Printer IP Address", central);
    auto* ipLayout = new QHBoxLayout(ipGroup);
    ipLayout->addWidget(new QLabel("IP Address:", ipGroup));
    ipEdit_ = new QLineEdit(ipGroup);
    ipEdit_->setPlaceholderText("192.168.1.87");
    ipLayout->addWidget(ipEdit_, 1);
    topRow->addWidget(ipGroup, 1);

    root->addLayout(topRow);

    // Power-off timer + TI received time
    auto* row2 = new QHBoxLayout();

    auto* poGroup = new QGroupBox("Power-off Timer (minutes)", central);
    auto* poLayout = new QHBoxLayout(poGroup);
    getPoBtn_ = new QPushButton("Get", poGroup);
    poTimerEdit_ = new QLineEdit(poGroup);
    poTimerEdit_->setValidator(new QIntValidator(0, 65535, poTimerEdit_));
    poTimerEdit_->setAlignment(Qt::AlignCenter);
    setPoBtn_ = new QPushButton("Set", poGroup);
    poLayout->addWidget(getPoBtn_);
    poLayout->addWidget(poTimerEdit_, 1);
    poLayout->addWidget(setPoBtn_);
    row2->addWidget(poGroup, 1);

    auto* tiGroup = new QGroupBox("TI Received Time (date)", central);
    auto* tiLayout = new QHBoxLayout(tiGroup);
    getTiBtn_ = new QPushButton("Get", tiGroup);
    dateEdit_ = new QDateEdit(tiGroup);
    dateEdit_->setDisplayFormat("yyyy-MM-dd");
    dateEdit_->setCalendarPopup(true);
    dateEdit_->setDate(QDate::currentDate());
    setTiBtn_ = new QPushButton("Set", tiGroup);
    tiLayout->addWidget(getTiBtn_);
    tiLayout->addWidget(dateEdit_, 1);
    tiLayout->addWidget(setTiBtn_);
    row2->addWidget(tiGroup, 1);

    root->addLayout(row2);

    // MAC + serial
    auto* row3 = new QHBoxLayout();

    auto* macGroup = new QGroupBox("WiFi MAC Address", central);
    auto* macLayout = new QHBoxLayout(macGroup);
    getMacBtn_ = new QPushButton("Get", macGroup);
    macEdit_ = new QLineEdit(macGroup);
    macEdit_->setAlignment(Qt::AlignCenter);
    macEdit_->setPlaceholderText("AA-BB-CC-DD-EE-FF");
    setMacBtn_ = new QPushButton("Set", macGroup);
    macLayout->addWidget(getMacBtn_);
    macLayout->addWidget(macEdit_, 1);
    macLayout->addWidget(setMacBtn_);
    row3->addWidget(macGroup, 1);

    auto* serGroup = new QGroupBox("Printer Serial Number", central);
    auto* serLayout = new QHBoxLayout(serGroup);
    getSerialBtn_ = new QPushButton("Get", serGroup);
    serialEdit_ = new QLineEdit(serGroup);
    serialEdit_->setAlignment(Qt::AlignCenter);
    auto* serValidator = new QRegularExpressionValidator(
        QRegularExpression("[A-Z0-9]{0,10}"), serialEdit_);
    serialEdit_->setValidator(serValidator);
    setSerialBtn_ = new QPushButton("Set", serGroup);
    serLayout->addWidget(getSerialBtn_);
    serLayout->addWidget(serialEdit_, 1);
    serLayout->addWidget(setSerialBtn_);
    row3->addWidget(serGroup, 1);

    root->addLayout(row3);

    // Query buttons
    auto* queryRow = new QHBoxLayout();
    statusBtn_ = new QPushButton("Printer\nStatus", central);
    webBtn_ = new QPushButton("Printer\nWeb interface", central);
    cleanBtn_ = new QPushButton("Clean\nNozzles", central);
    detectConfigBtn_ = new QPushButton("Detect\nConfiguration", central);
    tempResetBtn_ = new QPushButton("Temporary Reset\nWaste Ink Levels", central);
    for (auto* b : {statusBtn_, webBtn_, cleanBtn_, detectConfigBtn_, tempResetBtn_}) {
        queryRow->addWidget(b, 1);
    }
    root->addLayout(queryRow);

    // Tweak buttons
    auto* tweakRow = new QHBoxLayout();
    detectPrintersBtn_ = new QPushButton("Detect\nPrinters", central);
    detectKeysBtn_ = new QPushButton("Detect\nAccess Keys", central);
    printTestsBtn_ = new QPushButton("Print\nTests", central);
    readEepromBtn_ = new QPushButton("Read\nEEPROM", central);
    writeEepromBtn_ = new QPushButton("Write\nEEPROM", central);
    resetWasteBtn_ = new QPushButton("Reset Waste\nInk Levels", central);
    for (auto* b : {detectPrintersBtn_, detectKeysBtn_, printTestsBtn_,
                    readEepromBtn_, writeEepromBtn_, resetWasteBtn_}) {
        tweakRow->addWidget(b, 1);
    }
    root->addLayout(tweakRow);

    // Status display: stacked text / tree
    auto* statusGroup = new QGroupBox("Status", central);
    auto* statusLayout = new QVBoxLayout(statusGroup);
    displayStack_ = new QStackedWidget(statusGroup);
    statusText_ = new QPlainTextEdit(statusGroup);
    statusText_->setReadOnly(true);
    tree_ = new QTreeWidget(statusGroup);
    tree_->setColumnCount(2);
    tree_->setHeaderLabels({"Key", "Value"});
    displayStack_->addWidget(statusText_);
    displayStack_->addWidget(tree_);

    auto* viewRow = new QHBoxLayout();
    auto* showTextBtn = new QPushButton("Text view", statusGroup);
    auto* showTreeBtn = new QPushButton("Tree view", statusGroup);
    connect(showTextBtn, &QPushButton::clicked, this, [this] { displayStack_->setCurrentWidget(statusText_); });
    connect(showTreeBtn, &QPushButton::clicked, this, [this] { displayStack_->setCurrentWidget(tree_); });
    viewRow->addStretch();
    viewRow->addWidget(showTextBtn);
    viewRow->addWidget(showTreeBtn);
    statusLayout->addLayout(viewRow);
    statusLayout->addWidget(displayStack_, 1);
    root->addWidget(statusGroup, 1);

    // Signals
    connect(modelCombo_, &QComboBox::currentTextChanged, this, &MainWindow::onModelOrIpChanged);
    connect(ipEdit_, &QLineEdit::textChanged, this, &MainWindow::onModelOrIpChanged);

    connect(statusBtn_, &QPushButton::clicked, this, &MainWindow::onPrinterStatus);
    connect(webBtn_, &QPushButton::clicked, this, &MainWindow::onWebInterface);
    connect(cleanBtn_, &QPushButton::clicked, this, &MainWindow::onCleanNozzles);
    connect(detectConfigBtn_, &QPushButton::clicked, this, &MainWindow::onDetectConfiguration);
    connect(tempResetBtn_, &QPushButton::clicked, this, &MainWindow::onTempResetWasteInk);

    connect(detectPrintersBtn_, &QPushButton::clicked, this, &MainWindow::onDetectPrinters);
    connect(detectKeysBtn_, &QPushButton::clicked, this, &MainWindow::onDetectAccessKeys);
    connect(printTestsBtn_, &QPushButton::clicked, this, &MainWindow::onPrintTests);
    connect(readEepromBtn_, &QPushButton::clicked, this, &MainWindow::onReadEeprom);
    connect(writeEepromBtn_, &QPushButton::clicked, this, &MainWindow::onWriteEeprom);
    connect(resetWasteBtn_, &QPushButton::clicked, this, &MainWindow::onResetWasteInk);

    connect(getPoBtn_, &QPushButton::clicked, this, &MainWindow::onGetPowerOff);
    connect(setPoBtn_, &QPushButton::clicked, this, &MainWindow::onSetPowerOff);
    connect(getTiBtn_, &QPushButton::clicked, this, &MainWindow::onGetTiDate);
    connect(setTiBtn_, &QPushButton::clicked, this, &MainWindow::onSetTiDate);
    connect(getMacBtn_, &QPushButton::clicked, this, &MainWindow::onGetMac);
    connect(setMacBtn_, &QPushButton::clicked, this, &MainWindow::onSetMac);
    connect(getSerialBtn_, &QPushButton::clicked, this, &MainWindow::onGetSerial);
    connect(setSerialBtn_, &QPushButton::clicked, this, &MainWindow::onSetSerial);

    return central;
}

void MainWindow::appendLog(const QString& tag, const QString& message, const QString& color) {
    displayStack_->setCurrentWidget(statusText_);
    statusText_->appendHtml(
        QString("<span style=\"color:%1;font-weight:bold\">%2</span>%3")
            .arg(color, tag, message.toHtmlEscaped()));
}

void MainWindow::appendPlain(const QString& text) {
    displayStack_->setCurrentWidget(statusText_);
    statusText_->appendPlainText(text);
}

bool MainWindow::validateSelection() {
    if (!isValidIp(ipEdit_->text())) {
        appendLog("[ERROR]", kNoConfError, "red");
        return false;
    }
    if (modelCombo_->currentText().isEmpty()) {
        appendLog("[ERROR]", kNoConfError, "red");
        return false;
    }
    return true;
}

std::unique_ptr<EpsonPrinter> MainWindow::makePrinter() const {
    auto printer = std::make_unique<EpsonPrinter>(
        db_, modelCombo_->currentText().toStdString(),
        ipEdit_->text().toStdString());
    printer->set_timeout_ms(timeoutMs_);
    printer->set_retries(retries_);
    return printer;
}

void MainWindow::setBusy(bool busy) {
    setEnabled(!busy);
    QApplication::setOverrideCursor(busy ? Qt::WaitCursor : Qt::ArrowCursor);
    if (!busy) {
        QApplication::restoreOverrideCursor();
    }
}

void MainWindow::runTask(const QString& busyLabel,
                         std::function<std::pair<QString, QString>(EpsonPrinter&)> job,
                         bool showTree) {
    if (activeTask_) {
        return;
    }
    appendLog("[INFO]", " " + busyLabel + "...\n", "green");
    setBusy(true);

    auto db = db_;
    const std::string model = modelCombo_->currentText().toStdString();
    const std::string ip = ipEdit_->text().toStdString();
    const int timeout = timeoutMs_;
    const int retries = retries_;

    activeTask_ = new FunctionTask([db, model, ip, timeout, retries, job]()
                                       -> FunctionTask::Result {
        EpsonPrinter printer(db, model, ip);
        printer.set_timeout_ms(timeout);
        printer.set_retries(retries);
        return job(printer);
    });

    connect(activeTask_, &FunctionTask::finishedWithResult, this,
            [this, showTree](const QString& log, const QString& json) {
                if (!log.isEmpty()) {
                    statusText_->appendHtml(log);
                }
                if (showTree && !json.isEmpty()) {
                    showJsonTree(json);
                }
                setBusy(false);
                activeTask_->deleteLater();
                activeTask_ = nullptr;
            });
    connect(activeTask_, &QThread::finished, activeTask_, &QObject::deleteLater);
    activeTask_->start();
}

void MainWindow::showJsonTree(const QString& json) {
    tree_->clear();
    try {
        const auto parsed = nlohmann::json::parse(json.toStdString());
        auto* root = tree_->invisibleRootItem();
        addJsonToTree(root, parsed);
        tree_->expandAll();
        tree_->resizeColumnToContents(0);
        displayStack_->setCurrentWidget(tree_);
    } catch (...) {
        // ignore parse failures
    }
}

void MainWindow::onModelOrIpChanged() {
    const bool hasIp = isValidIp(ipEdit_->text());
    const bool hasModel = !modelCombo_->currentText().isEmpty();

    std::optional<PrinterParams> params;
    if (hasModel) {
        params = db_.params_for(modelCombo_->currentText().toStdString());
    }

    const bool ready = hasIp && hasModel && params.has_value();
    EpsonPrinter probe(db_, modelCombo_->currentText().toStdString(), ipEdit_->text().toStdString());

    statusBtn_->setEnabled(hasIp);
    webBtn_->setEnabled(hasIp);
    detectKeysBtn_->setEnabled(hasIp);
    detectPrintersBtn_->setEnabled(true);

    readEepromBtn_->setEnabled(ready && probe.has_feature("read_key"));
    cleanBtn_->setEnabled(ready && probe.has_feature("read_key"));
    printTestsBtn_->setEnabled(ready && probe.has_feature("read_key"));
    tempResetBtn_->setEnabled(ready && probe.has_feature("read_key"));
    detectConfigBtn_->setEnabled(ready && probe.has_feature("read_key"));
    writeEepromBtn_->setEnabled(ready && probe.has_feature("write_key"));
    resetWasteBtn_->setEnabled(ready && probe.has_feature("reset_waste"));

    const bool po = ready && probe.has_feature("Power off timer");
    getPoBtn_->setEnabled(po);
    setPoBtn_->setEnabled(po);
    poTimerEdit_->setEnabled(po);

    const bool ti = ready && probe.has_feature("First TI received time");
    getTiBtn_->setEnabled(ti);
    setTiBtn_->setEnabled(ti);
    dateEdit_->setEnabled(ti);

    const bool mac = ready && probe.has_feature("wifi_mac_address");
    getMacBtn_->setEnabled(mac);
    setMacBtn_->setEnabled(mac);
    macEdit_->setEnabled(mac);

    const bool serial = ready && probe.has_feature("serial_number");
    getSerialBtn_->setEnabled(serial);
    setSerialBtn_->setEnabled(serial);
    serialEdit_->setEnabled(serial);
}

void MainWindow::onDetectPrinters() {
    setBusy(true);
    appendLog("[INFO]", " Scanning the local network for printers...\n", "green");
    QApplication::processEvents();

    const std::string filter = ipEdit_->text().toStdString();
    const auto found = epson::discover_printers(filter);

    if (found.empty()) {
        appendLog("[WARNING]", " No printers found.\n", "blue");
    } else {
        for (const auto& printer : found) {
            EpsonPrinter probe(db_, {}, printer.ip);
            probe.set_timeout_ms(timeoutMs_);
            QString name;
            const auto info = probe.get_snmp_info("Model");
            if (info.contains("Model")) {
                name = QString::fromStdString(info["Model"].get<std::string>());
            }
            appendLog("[INFO]",
                      QString(" Found %1 (%2) %3\n")
                          .arg(QString::fromStdString(printer.ip),
                               QString::fromStdString(printer.hostname), name),
                      "green");
            if (found.size() == 1) {
                ipEdit_->setText(QString::fromStdString(printer.ip));
                if (!name.isEmpty()) {
                    for (const auto& model : epson::get_printer_candidates(name.toStdString())) {
                        const int idx = modelCombo_->findText(QString::fromStdString(model));
                        if (idx >= 0) {
                            modelCombo_->setCurrentIndex(idx);
                            break;
                        }
                    }
                }
            }
        }
    }
    setBusy(false);
}

void MainWindow::onPrinterStatus() {
    if (!isValidIp(ipEdit_->text())) {
        appendLog("[ERROR]", kNoConfError, "red");
        return;
    }
    runTask("Querying printer status",
            [](EpsonPrinter& printer) -> FunctionTask::Result {
                const auto stats = printer.stats();
                if (stats.empty()) {
                    return {"<span style=\"color:red;font-weight:bold\">[ERROR]</span>"
                            " No information returned.\n", {}};
                }
                return {"<span style=\"color:green;font-weight:bold\">[INFO]</span>"
                        " Printer status retrieved.\n",
                        QString::fromStdString(stats.dump())};
            },
            true);
}

void MainWindow::onWebInterface() {
    if (!isValidIp(ipEdit_->text())) {
        appendLog("[ERROR]", kNoConfError, "red");
        return;
    }
    QDesktopServices::openUrl(QUrl("http://" + ipEdit_->text()));
}

void MainWindow::onCleanNozzles() {
    if (!isValidIp(ipEdit_->text())) {
        appendLog("[ERROR]", kNoConfError, "red");
        return;
    }

    const QStringList groups = {
        "Clean all nozzles",
        "Clean the black ink nozzle",
        "Clean the color ink nozzles",
        "Head cleaning (alternative mode)",
    };
    bool ok = false;
    const QString choice = QInputDialog::getItem(
        this, "Clean Nozzles Options",
        "The printer performs nozzles cleaning by flushing excess ink through "
        "the nozzles.\n\nSelect nozzle group:",
        groups, 0, false, &ok);
    if (!ok) {
        appendLog("[WARNING]", " Nozzles cleaning operation aborted by user.\n", "blue");
        return;
    }
    const int groupIndex = groups.indexOf(choice);

    const auto powerAnswer = QMessageBox::question(
        this, "Power Clean",
        "Enable Power Clean?\n\nPower Clean uses a significant amount of ink to "
        "flush the nozzles, and more rapidly fills the internal waste ink tank.",
        QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
    const bool powerClean = (powerAnswer == QMessageBox::Yes);

    runTask("Cleaning nozzles",
            [groupIndex, powerClean](EpsonPrinter& printer) -> FunctionTask::Result {
                const auto result = printer.print_clean_nozzles(groupIndex, powerClean, 3);
                if (!result.has_value()) {
                    return {"<span style=\"color:red;font-weight:bold\">[ERROR]</span>"
                            " Nozzle cleaning could not be initiated.\n", {}};
                }
                if (!*result) {
                    return {"<span style=\"color:red;font-weight:bold\">[ERROR]</span>"
                            " Printer is unreachable or offline.\n", {}};
                }
                return {"<span style=\"color:green;font-weight:bold\">[INFO]</span>"
                        " Initiated cleaning of nozzles.\n", {}};
            });
}

void MainWindow::onPrintTests() {
    if (!isValidIp(ipEdit_->text())) {
        appendLog("[ERROR]", kNoConfError, "red");
        return;
    }

    const QStringList options = {
        "Print standard nozzle test",
        "Print alternative nozzle test",
        "Color test pattern (for XP-200 range)",
        "Advance paper of one or n lines",
        "Feed one or more sheets",
    };
    bool ok = false;
    const QString choice = QInputDialog::getItem(
        this, "Print Test Options", "Select test:", options, 0, false, &ok);
    if (!ok) {
        appendLog("[WARNING]", " Print test aborted by user.\n", "blue");
        return;
    }
    const int index = options.indexOf(choice);

    int numTests = 1;
    if (index >= 3) {
        numTests = QInputDialog::getInt(this, "Print Test Options",
                                        "Number of tests:", 1, 1, 999, 1, &ok);
        if (!ok) {
            appendLog("[WARNING]", " Print test aborted by user.\n", "blue");
            return;
        }
    }

    const QString label = options.at(index);
    runTask("Running print test",
            [index, numTests, label](EpsonPrinter& printer) -> FunctionTask::Result {
                std::optional<bool> result;
                QString successMsg;
                if (index == 0) {
                    result = printer.print_check_nozzles(0);
                    successMsg = " Standard nozzle test printed.\n";
                } else if (index == 1) {
                    result = printer.print_check_nozzles(1);
                    successMsg = " Alternative nozzle test printed.\n";
                } else if (index == 2) {
                    result = printer.print_test_color_pattern();
                    successMsg = " Color pattern printed.\n";
                } else {
                    EscP2 escp2;
                    std::vector<std::uint8_t> payload;
                    if (index == 3) {
                        for (int i = 0; i < numTests; ++i) {
                            payload.push_back(0x0D);
                            payload.push_back(0x0A);
                        }
                    } else {
                        for (int i = 0; i < numTests; ++i) {
                            payload.insert(payload.end(),
                                           escp2.INITIALIZE_PRINTER.begin(),
                                           escp2.INITIALIZE_PRINTER.end());
                            payload.push_back(0x0D);
                            payload.push_back(0x0A);
                            payload.insert(payload.end(), escp2.FF.begin(),
                                           escp2.FF.end());
                            payload.insert(payload.end(),
                                           escp2.INITIALIZE_PRINTER.begin(),
                                           escp2.INITIALIZE_PRINTER.end());
                        }
                    }
                    result = printer.send_lpr_payload(payload, "Print tests");
                    successMsg = " Paper movement executed.\n";
                }

                if (!result.has_value()) {
                    return {"<span style=\"color:red;font-weight:bold\">[ERROR]</span>"
                            " Test could not be initiated.\n", {}};
                }
                if (!*result) {
                    return {"<span style=\"color:red;font-weight:bold\">[ERROR]</span>"
                            " Printer unreachable or offline.\n", {}};
                }
                return {"<span style=\"color:green;font-weight:bold\">[INFO]</span>"
                        + successMsg, {}};
            });
}

void MainWindow::onDetectConfiguration() {
    if (!validateSelection()) {
        return;
    }
    runTask("Detecting configuration",
            [](EpsonPrinter& printer) -> FunctionTask::Result {
                nlohmann::json out = nlohmann::json::object();
                if (const auto serial = printer.get_serial_number()) {
                    out["serial_number"] = *serial;
                }
                if (const auto fw = printer.get_firmware_version()) {
                    out["firmware_version"] = *fw;
                }
                if (const auto waste = printer.get_waste_ink_levels()) {
                    out["waste_ink_levels"] = *waste;
                }
                if (const auto stats = printer.get_stats()) {
                    out["stats"] = *stats;
                }
                if (out.empty()) {
                    return {"<span style=\"color:red;font-weight:bold\">[ERROR]</span>"
                            " No configuration detected.\n", {}};
                }
                return {"<span style=\"color:green;font-weight:bold\">[INFO]</span>"
                        " Configuration detected.\n",
                        QString::fromStdString(out.dump())};
            },
            true);
}

void MainWindow::onTempResetWasteInk() {
    if (!validateSelection()) {
        return;
    }
    if (QMessageBox::question(this, "Temporary Reset Waste Ink",
                              "Temporarily reset the waste ink counters?\n"
                              "This is reset upon printer reboot.") != QMessageBox::Yes) {
        return;
    }
    runTask("Temporary reset of waste ink levels",
            [](EpsonPrinter& printer) -> FunctionTask::Result {
                const bool ok = printer.temporary_reset_waste();
                if (ok) {
                    return {"<span style=\"color:green;font-weight:bold\">[INFO]</span>"
                            " Temporary reset done.\n", {}};
                }
                return {"<span style=\"color:red;font-weight:bold\">[ERROR]</span>"
                        " Temporary reset failed.\n", {}};
            });
}

void MainWindow::onDetectAccessKeys() {
    if (!isValidIp(ipEdit_->text())) {
        appendLog("[ERROR]", kNoConfError, "red");
        return;
    }
    if (modelCombo_->currentText().isEmpty()) {
        appendLog("[ERROR]", " Select a base model first to brute-force its read key.\n", "red");
        return;
    }
    runTask("Detecting access keys (this can take minutes)",
            [](EpsonPrinter& printer) -> FunctionTask::Result {
                const auto key = printer.brute_force_read_key();
                if (key) {
                    return {QString("<span style=\"color:green;font-weight:bold\">[INFO]</span>"
                                    " read_key found: [%1, %2]\n")
                                .arg((*key)[0]).arg((*key)[1]),
                            {}};
                }
                return {"<span style=\"color:red;font-weight:bold\">[ERROR]</span>"
                        " Could not detect read_key.\n", {}};
            });
}

void MainWindow::onReadEeprom() {
    if (!validateSelection()) {
        return;
    }
    bool ok = false;
    const QString text = QInputDialog::getText(
        this, "Read EEPROM",
        "EEPROM addresses (comma-separated, decimal or 0x hex):",
        QLineEdit::Normal, "0", &ok);
    if (!ok || text.trimmed().isEmpty()) {
        return;
    }
    runTask("Reading EEPROM",
            [text](EpsonPrinter& printer) -> FunctionTask::Result {
                QString log;
                for (const QString& token : text.split(',', Qt::SkipEmptyParts)) {
                    bool parsed = false;
                    const int addr = token.trimmed().startsWith("0x")
                        ? token.trimmed().mid(2).toInt(&parsed, 16)
                        : token.trimmed().toInt(&parsed, 10);
                    if (!parsed) {
                        log += QString("<span style=\"color:red;font-weight:bold\">[ERROR]</span>"
                                       " Invalid address: %1<br>").arg(token);
                        continue;
                    }
                    const auto value = printer.read_eeprom(addr, "read_eeprom");
                    if (value) {
                        log += QString("EEPROM 0x%1 = %2: 0x%3 = %4<br>")
                                   .arg(addr, 0, 16)
                                   .arg(addr)
                                   .arg(QString::fromStdString(*value))
                                   .arg(QString::fromStdString(*value).toInt(nullptr, 16));
                    } else {
                        log += QString("<span style=\"color:red;font-weight:bold\">[ERROR]</span>"
                                       " Read error at 0x%1<br>").arg(addr, 0, 16);
                    }
                }
                return {log, {}};
            });
}

void MainWindow::onWriteEeprom() {
    if (!validateSelection()) {
        return;
    }
    bool ok = false;
    const QString text = QInputDialog::getText(
        this, "Write EEPROM",
        "Write pairs (addr:value, comma-separated):",
        QLineEdit::Normal, "", &ok);
    if (!ok || text.trimmed().isEmpty()) {
        return;
    }
    if (QMessageBox::warning(this, "Confirm EEPROM write",
                             "Writing to EEPROM is potentially dangerous.\n"
                             "Are you sure you want to proceed?",
                             QMessageBox::Yes | QMessageBox::No,
                             QMessageBox::No) != QMessageBox::Yes) {
        return;
    }
    runTask("Writing EEPROM",
            [text](EpsonPrinter& printer) -> FunctionTask::Result {
                QString log;
                for (const QString& pair : text.split(',', Qt::SkipEmptyParts)) {
                    const auto parts = pair.split(':');
                    if (parts.size() != 2) {
                        log += QString("<span style=\"color:red;font-weight:bold\">[ERROR]</span>"
                                       " Invalid pair: %1<br>").arg(pair);
                        continue;
                    }
                    bool a = false, v = false;
                    const QString at = parts[0].trimmed();
                    const QString vt = parts[1].trimmed();
                    const int addr = at.startsWith("0x") ? at.mid(2).toInt(&a, 16) : at.toInt(&a, 10);
                    const int value = vt.startsWith("0x") ? vt.mid(2).toInt(&v, 16) : vt.toInt(&v, 10);
                    if (!a || !v) {
                        log += QString("<span style=\"color:red;font-weight:bold\">[ERROR]</span>"
                                       " Invalid pair: %1<br>").arg(pair);
                        continue;
                    }
                    const bool wrote = printer.write_eeprom(addr, value, "write_eeprom");
                    log += wrote
                        ? QString("Wrote 0x%1 = %2<br>").arg(addr, 0, 16).arg(value)
                        : QString("<span style=\"color:red;font-weight:bold\">[ERROR]</span>"
                                  " Write failed at 0x%1<br>").arg(addr, 0, 16);
                }
                return {log, {}};
            });
}

void MainWindow::onResetWasteInk() {
    if (!validateSelection()) {
        return;
    }
    if (QMessageBox::warning(this, "Reset Waste Ink Levels",
                             "This permanently resets the waste ink counters.\n"
                             "Proceed only if a pad maintenance is planned.\n\n"
                             "Continue?",
                             QMessageBox::Yes | QMessageBox::No,
                             QMessageBox::No) != QMessageBox::Yes) {
        return;
    }
    runTask("Resetting waste ink levels",
            [](EpsonPrinter& printer) -> FunctionTask::Result {
                const bool ok = printer.reset_waste_ink_levels();
                return {ok
                    ? "<span style=\"color:green;font-weight:bold\">[INFO]</span>"
                      " Waste ink levels reset.\n"
                    : "<span style=\"color:red;font-weight:bold\">[ERROR]</span>"
                      " Failed to reset waste ink levels.\n", {}};
            });
}

void MainWindow::onGetPowerOff() {
    if (!validateSelection()) {
        return;
    }
    runTask("Reading power-off timer",
            [](EpsonPrinter& printer) -> FunctionTask::Result {
                const auto minutes = printer.get_poweroff_timer();
                if (minutes) {
                    return {QString("<span style=\"color:green;font-weight:bold\">[INFO]</span>"
                                    " Power-off timer: %1 minutes.\n").arg(*minutes), {}};
                }
                return {"<span style=\"color:red;font-weight:bold\">[ERROR]</span>"
                        " Cannot read power-off timer.\n", {}};
            });
}

void MainWindow::onSetPowerOff() {
    if (!validateSelection()) {
        return;
    }
    const int minutes = poTimerEdit_->text().toInt();
    runTask(QString("Setting power-off timer to %1 minutes").arg(minutes),
            [minutes](EpsonPrinter& printer) -> FunctionTask::Result {
                const bool ok = printer.write_poweroff_timer(minutes);
                return {ok
                    ? "<span style=\"color:green;font-weight:bold\">[INFO]</span>"
                      " Power-off timer set.\n"
                    : "<span style=\"color:red;font-weight:bold\">[ERROR]</span>"
                      " Failed to set power-off timer.\n", {}};
            });
}

void MainWindow::onGetTiDate() {
    if (!validateSelection()) {
        return;
    }
    runTask("Reading first TI received time",
            [](EpsonPrinter& printer) -> FunctionTask::Result {
                const auto stats = printer.get_stats("First TI received time");
                if (stats && stats->contains("First TI received time")) {
                    return {QString("<span style=\"color:green;font-weight:bold\">[INFO]</span>"
                                    " First TI received time: %1\n")
                                .arg(QString::fromStdString(
                                    (*stats)["First TI received time"].dump())), {}};
                }
                return {"<span style=\"color:red;font-weight:bold\">[ERROR]</span>"
                        " Cannot read first TI received time.\n", {}};
            });
}

void MainWindow::onSetTiDate() {
    if (!validateSelection()) {
        return;
    }
    const QDate date = dateEdit_->date();
    const int y = date.year(), m = date.month(), d = date.day();
    runTask(QString("Setting first TI received time to %1").arg(date.toString("yyyy-MM-dd")),
            [y, m, d](EpsonPrinter& printer) -> FunctionTask::Result {
                const bool ok = printer.write_first_ti_received_time(y, m, d);
                return {ok
                    ? "<span style=\"color:green;font-weight:bold\">[INFO]</span>"
                      " First TI received time set.\n"
                    : "<span style=\"color:red;font-weight:bold\">[ERROR]</span>"
                      " Failed to set first TI received time.\n", {}};
            });
}

void MainWindow::onGetMac() {
    if (!validateSelection()) {
        return;
    }
    runTask("Reading WiFi MAC address",
            [](EpsonPrinter& printer) -> FunctionTask::Result {
                const auto mac = printer.get_wifi_mac_address();
                if (mac) {
                    return {QString("<span style=\"color:green;font-weight:bold\">[INFO]</span>"
                                    " WiFi MAC address: %1\n")
                                .arg(QString::fromStdString(*mac)), {}};
                }
                return {"<span style=\"color:red;font-weight:bold\">[ERROR]</span>"
                        " Cannot read WiFi MAC address.\n", {}};
            });
}

void MainWindow::onSetMac() {
    if (!validateSelection()) {
        return;
    }
    const QString mac = macEdit_->text().trimmed();
    if (QMessageBox::warning(this, "Critical operation",
                             "Changing the MAC address is dangerous and requires a"
                             " printer restart to take effect.\n\nContinue?",
                             QMessageBox::Yes | QMessageBox::No,
                             QMessageBox::No) != QMessageBox::Yes) {
        return;
    }
    runTask(QString("Setting WiFi MAC address to %1").arg(mac),
            [mac](EpsonPrinter& printer) -> FunctionTask::Result {
                const bool ok = printer.write_wifi_mac_address(mac.toStdString());
                return {ok
                    ? "<span style=\"color:green;font-weight:bold\">[INFO]</span>"
                      " WiFi MAC address set. Restart the printer.\n"
                    : "<span style=\"color:red;font-weight:bold\">[ERROR]</span>"
                      " Failed to set WiFi MAC address.\n", {}};
            });
}

void MainWindow::onGetSerial() {
    if (!validateSelection()) {
        return;
    }
    runTask("Reading serial number",
            [](EpsonPrinter& printer) -> FunctionTask::Result {
                const auto serial = printer.get_serial_number();
                if (serial) {
                    return {QString("<span style=\"color:green;font-weight:bold\">[INFO]</span>"
                                    " Serial number: %1\n")
                                .arg(QString::fromStdString(*serial)), {}};
                }
                return {"<span style=\"color:red;font-weight:bold\">[ERROR]</span>"
                        " Cannot read serial number.\n", {}};
            });
}

void MainWindow::onSetSerial() {
    if (!validateSelection()) {
        return;
    }
    const QString serial = serialEdit_->text().trimmed();
    if (serial.size() != 10) {
        appendLog("[ERROR]", " Serial number must be 10 characters.\n", "red");
        return;
    }
    if (QMessageBox::warning(this, "Critical operation",
                             "Changing the serial number is dangerous.\n\nContinue?",
                             QMessageBox::Yes | QMessageBox::No,
                             QMessageBox::No) != QMessageBox::Yes) {
        return;
    }
    runTask(QString("Setting serial number to %1").arg(serial),
            [serial](EpsonPrinter& printer) -> FunctionTask::Result {
                const bool ok = printer.write_serial_number(serial.toStdString());
                return {ok
                    ? "<span style=\"color:green;font-weight:bold\">[INFO]</span>"
                      " Serial number set.\n"
                    : "<span style=\"color:red;font-weight:bold\">[ERROR]</span>"
                      " Failed to set serial number.\n", {}};
            });
}

void MainWindow::onLoadConfig() {
    const QString path = QFileDialog::getOpenFileName(
        this, "Load printer configuration JSON", {}, "JSON (*.json)");
    if (path.isEmpty()) {
        return;
    }
    try {
        const auto external = PrinterConfigDatabase::load_from_file(path.toStdString());
        db_.merge(external);
        const QString current = modelCombo_->currentText();
        modelCombo_->clear();
        for (const auto& model : db_.valid_models()) {
            modelCombo_->addItem(QString::fromStdString(model));
        }
        modelCombo_->setCurrentText(current);
        appendLog("[INFO]", " Configuration merged.\n", "green");
    } catch (const std::exception& ex) {
        appendLog("[ERROR]", QString(" %1\n").arg(ex.what()), "red");
    }
}

void MainWindow::onShowPrinterParams() {
    if (modelCombo_->currentText().isEmpty()) {
        appendLog("[ERROR]", " Select a printer model first.\n", "red");
        return;
    }
    const auto params = db_.params_for(modelCombo_->currentText().toStdString());
    if (!params) {
        appendLog("[ERROR]", " Unknown model.\n", "red");
        return;
    }
    nlohmann::json out;
    out["read_key"] = params->read_key;
    out["write_key"] = params->write_key;
    if (params->main_waste) {
        out["main_waste"]["oids"] = params->main_waste->oids;
        out["main_waste"]["divider"] = params->main_waste->divider;
    }
    if (!params->serial_number.empty()) {
        out["serial_number"] = params->serial_number;
    }
    if (!params->wifi_mac_address.empty()) {
        out["wifi_mac_address"] = params->wifi_mac_address;
    }
    if (!params->stats.empty()) {
        out["stats"] = params->stats;
    }
    showJsonTree(QString::fromStdString(out.dump()));
}

void MainWindow::onAbout() {
    QMessageBox::about(
        this, "Epson Printer Configuration Tool",
        "Epson Printer Configuration Tool (C++/Qt6 port)\n\n"
        "Configure and monitor Epson printers via SNMP.\n"
        "EUPL-1.2 License.");
}

}  // namespace epson::gui
