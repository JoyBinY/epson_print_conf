#include <QApplication>
#include <QMessageBox>

#include "epson_print_conf/printer_config.hpp"
#include "main_window.hpp"

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    QApplication::setApplicationName("Epson Printer Configuration Tool");

    epson::PrinterConfigDatabase db;
    try {
        db = epson::PrinterConfigDatabase::load_embedded_default();
    } catch (const std::exception& ex) {
        QMessageBox::critical(nullptr, "Configuration error",
                              QString("Cannot load printer configuration:\n%1").arg(ex.what()));
        return 1;
    }

    epson::gui::MainWindow window(std::move(db));
    window.show();
    return app.exec();
}
