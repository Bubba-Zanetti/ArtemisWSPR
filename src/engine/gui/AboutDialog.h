#pragma once
#include <QDialog>

namespace artemiswspr {

// What the program is, its version and who made it. Same layout as KiwiSDR FreeDV's.
class AboutDialog : public QDialog {
    Q_OBJECT
public:
    explicit AboutDialog(QWidget* parent = nullptr);
};

} // namespace artemiswspr
