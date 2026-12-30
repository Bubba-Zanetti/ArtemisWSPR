#pragma once
#include <QDateTime>
#include <QWidget>
#include "WsprnetQuery.h"

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QSettings;
class QSpinBox;
class QTableWidget;
class QTimer;

namespace artemiswspr {

// The WSPRnet spot database, searched for the operator's own call by default.
// Contacts wsprnet.org only while the panel is open.
class SpotDbPanel : public QWidget {
    Q_OBJECT
public:
    explicit SpotDbPanel(QWidget* parent = nullptr);
    void setMyCall(const QString& call);
    void setActive(bool open);                   // opened or closed by the operator
    void load(QSettings& s);
    void save(QSettings& s) const;

private:
    enum Show { HeardMe, HeardByMe, Both, OtherCalls };
    void refresh();
    void updateFields();
    void resetQuery();
    void onTable(const WsprnetQuery::Table& t);
    WsprnetQuery::Params params() const;

    WsprnetQuery* m_query = nullptr;
    QTimer*       m_auto = nullptr;
    QString       m_myCall;
    bool          m_active = false;
    QDateTime     m_lastAsked;

    QComboBox*    m_show = nullptr;
    QPushButton*  m_optionsBtn = nullptr;
    QPushButton*  m_refreshBtn = nullptr;
    QWidget*      m_options = nullptr;
    QComboBox*    m_band = nullptr;
    QComboBox*    m_mode = nullptr;
    QComboBox*    m_period = nullptr;
    QComboBox*    m_sort = nullptr;
    QSpinBox*     m_count = nullptr;
    QLineEdit*    m_call = nullptr;
    QLineEdit*    m_reporter = nullptr;
    QCheckBox*    m_reverse = nullptr;
    QCheckBox*    m_unique = nullptr;
    QCheckBox*    m_noSpecial = nullptr;
    QCheckBox*    m_autoBox = nullptr;
    QTableWidget* m_table = nullptr;
    QLabel*       m_status = nullptr;
};

} // namespace artemiswspr
