#pragma once

#include <functional>
#include <memory>

#include <QMainWindow>

#include "epson_print_conf/epson_printer.hpp"
#include "epson_print_conf/printer_config.hpp"

class QComboBox;
class QLineEdit;
class QDateEdit;
class QPushButton;
class QPlainTextEdit;
class QTreeWidget;
class QStackedWidget;
class QToolButton;

namespace epson::gui {

class FunctionTask;

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(PrinterConfigDatabase db, QWidget* parent = nullptr);

private slots:
    void onModelOrIpChanged();
    void onDetectPrinters();
    void onPrinterStatus();
    void onWebInterface();
    void onCleanNozzles();
    void onDetectConfiguration();
    void onTempResetWasteInk();
    void onDetectAccessKeys();
    void onPrintTests();
    void onReadEeprom();
    void onWriteEeprom();
    void onResetWasteInk();
    void onGetPowerOff();
    void onSetPowerOff();
    void onGetTiDate();
    void onSetTiDate();
    void onGetMac();
    void onSetMac();
    void onGetSerial();
    void onSetSerial();
    void onLoadConfig();
    void onShowPrinterParams();
    void onAbout();

private:
    QWidget* buildCentral();
    void appendLog(const QString& tag, const QString& message, const QString& color);
    void appendPlain(const QString& text);
    bool validateSelection();
    std::unique_ptr<EpsonPrinter> makePrinter() const;
    void runTask(const QString& busyLabel,
                 std::function<std::pair<QString, QString>(EpsonPrinter&)> job,
                 bool showTree = false);
    void showJsonTree(const QString& json);
    void setBusy(bool busy);

    PrinterConfigDatabase db_;

    QComboBox* modelCombo_ = nullptr;
    QLineEdit* ipEdit_ = nullptr;

    QLineEdit* poTimerEdit_ = nullptr;
    QPushButton* getPoBtn_ = nullptr;
    QPushButton* setPoBtn_ = nullptr;

    QDateEdit* dateEdit_ = nullptr;
    QPushButton* getTiBtn_ = nullptr;
    QPushButton* setTiBtn_ = nullptr;

    QLineEdit* macEdit_ = nullptr;
    QPushButton* getMacBtn_ = nullptr;
    QPushButton* setMacBtn_ = nullptr;

    QLineEdit* serialEdit_ = nullptr;
    QPushButton* getSerialBtn_ = nullptr;
    QPushButton* setSerialBtn_ = nullptr;

    QPushButton* statusBtn_ = nullptr;
    QPushButton* webBtn_ = nullptr;
    QPushButton* cleanBtn_ = nullptr;
    QPushButton* detectConfigBtn_ = nullptr;
    QPushButton* tempResetBtn_ = nullptr;

    QPushButton* detectPrintersBtn_ = nullptr;
    QPushButton* detectKeysBtn_ = nullptr;
    QPushButton* printTestsBtn_ = nullptr;
    QPushButton* readEepromBtn_ = nullptr;
    QPushButton* writeEepromBtn_ = nullptr;
    QPushButton* resetWasteBtn_ = nullptr;

    QStackedWidget* displayStack_ = nullptr;
    QPlainTextEdit* statusText_ = nullptr;
    QTreeWidget* tree_ = nullptr;

    FunctionTask* activeTask_ = nullptr;
    int timeoutMs_ = 2000;
    int retries_ = 1;
};

}  // namespace epson::gui
