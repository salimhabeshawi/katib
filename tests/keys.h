#pragma once
#include <QApplication>
#include <QKeyEvent>
#include <QRegularExpression>

// Sends keys written like "ciwnew<Esc>". Special: <Esc> <CR> <BS> <Del> <Tab> <S-Tab> <lt> <C-x>.
inline void sendKeys(QWidget *w, const QString &keys)
{
    static const QRegularExpression token(QStringLiteral("<(Esc|CR|BS|Del|Tab|S-Tab|lt|C-.)>|."), QRegularExpression::DotMatchesEverythingOption);
    for (auto it = token.globalMatch(keys); it.hasNext();) {
        const auto m = it.next();
        const QString name = m.captured(1);
        int key = 0;
        QString text;
        Qt::KeyboardModifiers mods;
        if (name.isEmpty() || name == u"lt") {
            text = name.isEmpty() ? m.captured() : QStringLiteral("<");
            key = text[0].toUpper().unicode();
            if (text[0].isUpper())
                mods = Qt::ShiftModifier;
        } else if (name == u"Esc") { key = Qt::Key_Escape; text = QChar(27);
        } else if (name == u"CR") { key = Qt::Key_Return; text = u'\r';
        } else if (name == u"BS") { key = Qt::Key_Backspace; text = QChar(8);
        } else if (name == u"Tab") { key = Qt::Key_Tab; text = u'\t';
        } else if (name == u"S-Tab") { key = Qt::Key_Backtab; mods = Qt::ShiftModifier;
        } else if (name == u"Del") { key = Qt::Key_Delete; text = QChar(127);
        } else {
            key = name[2].toUpper().unicode();
            text = QChar(name[2].toUpper().unicode() & 31);
            mods = Qt::ControlModifier;
        }
        QKeyEvent press(QEvent::KeyPress, key, mods, text);
        QApplication::sendEvent(w, &press);
    }
}
