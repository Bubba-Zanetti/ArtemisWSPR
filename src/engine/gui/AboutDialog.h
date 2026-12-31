#pragma once
#include <QDialog>
#include <functional>

namespace artemiswspr {

// What the program is, its version and who made it. Same layout as KiwiSDR FreeDV's.
class AboutDialog : public QDialog {
    Q_OBJECT
public:
    // diagnostics() gives the text to copy, already safe to post.
    AboutDialog(std::function<QString()> diagnostics, std::function<void()> reportBug, QWidget* parent = nullptr);
};

// The quick start guide, in a window that can stay open beside the program.
void showQuickStart(QWidget* parent);

} // namespace artemiswspr
