#pragma once
#include <QFormLayout>
#include <QString>
#include <QTextDocument>
#include <QWidget>

namespace artemiswspr {

// Hover help. Windows of plain text never wrap, so anything long is made rich text.
inline QString helpText(const QString& s)
{
    if (s.isEmpty() || Qt::mightBeRichText(s)) return s;
    return QStringLiteral("<qt>%1</qt>").arg(s.toHtmlEscaped().replace(QLatin1Char('\n'), QLatin1String("<br>")));
}

inline void setHelp(QWidget* w, const QString& s)
{
    const QString t = helpText(s);
    if (w->toolTip() != t) w->setToolTip(t);
}

// Wraps every help text under a window, and gives form labels the help of their field.
inline void finishHelp(QWidget* window)
{
    for (QWidget* w : window->findChildren<QWidget*>())
        if (w->toolTip().size() > 60) setHelp(w, w->toolTip());
    for (QFormLayout* f : window->findChildren<QFormLayout*>())
        for (int r = 0; r < f->rowCount(); ++r) {
            auto* label = f->itemAt(r, QFormLayout::LabelRole);
            auto* field = f->itemAt(r, QFormLayout::FieldRole);
            if (label && field && label->widget() && field->widget() && label->widget()->toolTip().isEmpty())
                label->widget()->setToolTip(field->widget()->toolTip());
        }
}

} // namespace artemiswspr
