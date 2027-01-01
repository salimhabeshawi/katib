#include "language.h"
#include <QApplication>
#include <QHash>
#include <QLocale>
#include <QTranslator>

namespace {
struct Pair { const char *english; const char16_t *arabic; };
constexpr Pair kArabic[] = {
    // Commands
    { "New file", u"ملف جديد" },
    { "Open or create folder", u"فتح مجلد أو إنشاؤه" },
    { "Save now", u"حفظ الآن" },
    { "Rename file", u"إعادة تسمية الملف" },
    { "Delete file", u"حذف الملف" },
    { "Move file to trash", u"نقل الملف إلى المهملات" },
    { "Find", u"بحث" },
    { "Find next", u"النتيجة التالية" },
    { "Find previous", u"النتيجة السابقة" },
    { "Preview", u"معاينة" },
    { "Preview in its own window", u"معاينة في نافذة مستقلة" },
    { "Export as PDF", u"تصدير بصيغة PDF" },
    { "Export as Word", u"تصدير بصيغة Word" },
    { "Export as HTML", u"تصدير بصيغة HTML" },
    { "Page: margins", u"الصفحة: الهوامش" },
    { "Page: text size", u"الصفحة: حجم النص" },
    { "Page: font", u"الصفحة: الخط" },
    { "Page: numbers on or off", u"الصفحة: إظهار الأرقام أو إخفاؤها" },
    { "Show or hide sidebar", u"إظهار الشريط الجانبي أو إخفاؤه" },
    { "Change text direction", u"تغيير اتجاه النص" },
    { "Type Arabic with Latin letters", u"كتابة العربية بالحروف اللاتينية" },
    { "Next spelling mistake", u"الخطأ الإملائي التالي" },
    { "Spellcheck on or off", u"تشغيل التدقيق الإملائي أو إيقافه" },
    { "Colour vowel marks on or off", u"تلوين التشكيل أو إيقافه" },
    { "Remove vowel marks", u"إزالة التشكيل" },
    { "Join letters while typing on or off", u"وصل الحروف أثناء الكتابة أو إيقافه" },
    { "Vim mode", u"نمط Vim" },
    { "Theme: follow system", u"المظهر: حسب النظام" },
    { "Theme: light", u"المظهر: فاتح" },
    { "Theme: dark", u"المظهر: داكن" },
    { "Language: follow system", u"اللغة: حسب النظام" },
    { "Language: English", u"اللغة: الإنجليزية (English)" },
    { "Language: Arabic (العربية)", u"اللغة: العربية" },
    { "Larger text", u"تكبير النص" },
    { "Smaller text", u"تصغير النص" },
    { "Default text size", u"حجم النص الأصلي" },
    { "Fullscreen", u"ملء الشاشة" },
    { "Quit", u"إنهاء" },
    // Window
    { "Open a folder of Markdown files, or start a new one.", u"افتح مجلدًا فيه ملفات Markdown، أو ابدأ ملفًا جديدًا." },
    { "Open folder", u"فتح مجلد" },
    { "Text direction (Ctrl+Alt+D)", u"اتجاه النص (Ctrl+Alt+D)" },
    { "Commands and files (Ctrl+Shift+P)", u"الأوامر والملفات (Ctrl+Shift+P)" },
    { "Type a command or file name", u"اكتب أمرًا أو اسم ملف" },
    { "Start writing…", u"ابدأ الكتابة…" },
    { "Words: %1", u"الكلمات: %1" },
    { "Auto", u"تلقائي" },
    { "RTL", u"من اليمين" },
    { "LTR", u"من اليسار" },
    { "%1 – Preview", u"%1 – معاينة" },
    { "Open", u"فتح" },
    { "Rename", u"إعادة تسمية" },
    { "Move to trash", u"نقل إلى المهملات" },
    { "Edit", u"تحرير" },
    { "Copy link", u"نسخ الرابط" },
    { "current", u"الحالي" },
    // Page
    { "Margins", u"الهوامش" },
    { "Narrow", u"ضيقة" },
    { "Normal", u"عادية" },
    { "Wide", u"واسعة" },
    { "Text size", u"حجم النص" },
    { "%1 points", u"%1 نقطة" },
    { "Font", u"الخط" },
    { "Pages will be numbered", u"ستُرقَّم الصفحات" },
    { "Pages will not be numbered", u"لن تُرقَّم الصفحات" },
    { "Export as %1", u"تصدير بصيغة %1" },
    { "Exported %1", u"صُدِّر الملف %1" },
    { "Could not export: %1", u"تعذر التصدير: %1" },
    { "PDF", u"PDF" },
    { "Word", u"Word" },
    { "HTML", u"HTML" },
    // Files
    { "New file name", u"اسم الملف الجديد" },
    { "untitled.md", u"ملف جديد.md" },
    { "Saved", u"حُفظ" },
    { "Not saved", u"لم يُحفظ" },
    { "%1 was not found.", u"لم يُعثر على %1." },
    { "%1 already exists.", u"%1 موجود من قبل." },
    { "Could not open %1", u"تعذر فتح %1" },
    { "Could not open %1: %2", u"تعذر فتح %1: %2" },
    { "Could not save %1: %2", u"تعذر حفظ %1: %2" },
    { "This file is not UTF-8 text.", u"هذا الملف ليس نصًا بترميز UTF-8." },
    { "Try again", u"إعادة المحاولة" },
    { "%1 was deleted or moved by another program.", u"حذف برنامج آخر الملف %1 أو نقله." },
    { "Save it again", u"حفظه من جديد" },
    { "Close it", u"إغلاقه" },
    { "Reloaded: the file changed on disk", u"أُعيد تحميل الملف لأنه تغيّر على القرص" },
    { "%1 was changed by another program, and you have unsaved changes.", u"غيّر برنامج آخر الملف %1، ولديك تغييرات لم تُحفظ." },
    { "Keep my version", u"الاحتفاظ بنسختي" },
    { "Use the other version", u"استخدام النسخة الأخرى" },
    { "Enter a file name inside this folder.", u"أدخل اسم ملف داخل هذا المجلد." },
    { "A file with that name already exists.", u"يوجد ملف بهذا الاسم." },
    { "Could not create the folder.", u"تعذر إنشاء المجلد." },
    { "Save the current changes first.", u"احفظ التغييرات الحالية أولًا." },
    { "Could not move the file to the trash: %1", u"تعذر نقل الملف إلى المهملات: %1" },
    { "Move %1 to the trash?", u"هل تريد نقل %1 إلى المهملات؟" },
    { "Your latest changes are not saved. Close anyway?", u"لم تُحفظ تغييراتك الأخيرة. هل تريد الإغلاق مع ذلك؟" },
    { "Close without saving", u"إغلاق دون حفظ" },
    { "No file is open", u"لا يوجد ملف مفتوح" },
    { "No earlier file", u"لا يوجد ملف سابق" },
    { "Unsaved changes. Add ! to throw them away", u"توجد تغييرات لم تُحفظ. أضف ! لتجاهلها" },
    { "That file exists. Add ! to replace it", u"الملف موجود. أضف ! لاستبداله" },
    // Finding and writing
    { "Find in this file", u"البحث في هذا الملف" },
    { "No matches.", u"لا توجد نتائج." },
    { "Spelling of %1", u"تصحيح %1" },
    { "No spelling mistakes", u"لا توجد أخطاء إملائية" },
    { "Looking for suggestions…", u"جارٍ البحث عن اقتراحات…" },
    { "No suggestions", u"لا توجد اقتراحات" },
    { "Add to dictionary", u"إضافة إلى القاموس" },
    { "Skip until Katib closes", u"تجاهل حتى إغلاق كاتب" },
    { "Spellcheck is on", u"التدقيق الإملائي يعمل" },
    { "Spellcheck is off", u"التدقيق الإملائي متوقف" },
    { "Vowel marks removed: %1", u"علامات التشكيل المحذوفة: %1" },
    { "No vowel marks here", u"لا يوجد تشكيل هنا" },
    { "Letters join while you type", u"تتصل الحروف أثناء الكتابة" },
    { "Letters join as usual", u"تتصل الحروف كالمعتاد" },
    { "Latin letters now give Arabic", u"الحروف اللاتينية تكتب العربية الآن" },
    { "Latin letters stay Latin", u"الحروف اللاتينية تبقى كما هي" },
    // Qt's own menus and buttons
    { "&Undo", u"تراجع" },
    { "&Redo", u"إعادة" },
    { "Cu&t", u"قص" },
    { "&Copy", u"نسخ" },
    { "Copy", u"نسخ" },
    { "Copy &Link Location", u"نسخ الرابط" },
    { "&Paste", u"لصق" },
    { "Delete", u"حذف" },
    { "Select All", u"تحديد الكل" },
    { "Select all", u"تحديد الكل" },
    { "Cancel", u"إلغاء" },
    { "&Cancel", u"إلغاء" },
    { "OK", u"موافق" },
    { "&OK", u"موافق" },
};

class Arabic : public QTranslator
{
public:
    bool isEmpty() const override { return false; }
    QString translate(const char *, const char *text, const char *, int) const override { return Language::arabic(QString::fromUtf8(text)); }
};
}

QString Language::arabic(const QString &english)
{
    static const QHash<QString, QString> all = [] {
        QHash<QString, QString> h;
        for (const Pair &p : kArabic)
            h.insert(QString::fromUtf8(p.english), QString::fromUtf16(p.arabic));
        return h;
    }();
    return all.value(english);
}

bool Language::apply(const QString &choice)
{
    static Arabic translator;
    static bool on = false;
    const bool want = choice.isEmpty() ? QLocale::system().language() == QLocale::Arabic : choice == u"ar";
    // Also when unchanged, because Qt sets a direction of its own from the system's language.
    QGuiApplication::setLayoutDirection(want ? Qt::RightToLeft : Qt::LeftToRight);
    if (want == on)
        return false;
    on = want;
    want ? QCoreApplication::installTranslator(&translator) : QCoreApplication::removeTranslator(&translator);
    return true;
}
