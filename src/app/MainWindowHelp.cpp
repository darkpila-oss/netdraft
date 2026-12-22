// SPDX-License-Identifier: GPL-3.0-or-later
// Help menu: the user manual (in the interface language) and the language choice.
#include "app/Language.h"
#include "app/MainWindow.h"

#include <QActionGroup>
#include <QApplication>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFile>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenuBar>
#include <QMessageBox>
#include <QProcess>
#include <QPushButton>
#include <QScrollBar>
#include <QSplitter>
#include <QAbstractTextDocumentLayout>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocumentFragment>
#include <QTextImageFormat>
#include <QTextBrowser>
#include <QTreeWidget>
#include <QUndoStack>
#include <QVBoxLayout>

namespace netd {

namespace {

QString manualFile(const QString &lang)
{
    const QString f = QStringLiteral(":/docs/manual/manual_%1.md").arg(lang);
    return QFile::exists(f) ? f : QStringLiteral(":/docs/manual/manual_en.md");
}

// The manual: the Markdown document on the right, its chapters on the left.
class ManualDialog : public QDialog {
public:
    explicit ManualDialog(QWidget *parent) : QDialog(parent)
    {
        setWindowTitle(MainWindow::tr("NetDraft User Manual"));
        resize(1100, 760);
        auto *split = new QSplitter(this);
        m_toc = new QTreeWidget(split);
        m_toc->setHeaderHidden(true);
        m_browser = new QTextBrowser(split);
        m_browser->setOpenExternalLinks(true);
        m_browser->setSearchPaths({QStringLiteral(":/docs/manual")});
        m_browser->viewport()->installEventFilter(this);
        split->addWidget(m_toc);
        split->addWidget(m_browser);
        split->setStretchFactor(1, 1);
        split->setSizes({280, 820});

        m_lang = new QComboBox(this);
        for (const QString &code : {QStringLiteral("it"), QStringLiteral("en")})
            if (QFile::exists(QStringLiteral(":/docs/manual/manual_%1.md").arg(code)))
                m_lang->addItem(code == QLatin1String("it") ? QStringLiteral("Italiano") : QStringLiteral("English"),
                                code);
        const int i = m_lang->findData(currentLanguage());
        m_lang->setCurrentIndex(i < 0 ? m_lang->findData(QStringLiteral("en")) : i);
        auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
        connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

        auto *bottom = new QHBoxLayout;
        bottom->addWidget(new QLabel(MainWindow::tr("Manual language:"), this));
        bottom->addWidget(m_lang);
        bottom->addStretch();
        bottom->addWidget(buttons);
        auto *lay = new QVBoxLayout(this);
        lay->addWidget(split, 1);
        lay->addLayout(bottom);

        connect(m_lang, &QComboBox::currentIndexChanged, this, [this] { load(); });
        connect(m_toc, &QTreeWidget::currentItemChanged, this, [this](QTreeWidgetItem *it) {
            if (!it)
                return;
            const QTextBlock b = m_browser->document()->findBlockByNumber(it->data(0, Qt::UserRole).toInt());
            const QRectF r = m_browser->document()->documentLayout()->blockBoundingRect(b);
            m_browser->verticalScrollBar()->setValue(int(r.top()));
        });
        load();
    }

private:
    void load()
    {
        const QString file = manualFile(m_lang->currentData().toString());
        m_browser->setSource(QUrl(QStringLiteral("qrc") + file), QTextDocument::MarkdownResource);
        fitImages();
        const QSignalBlocker block(m_toc);
        m_toc->clear();
        QTreeWidgetItem *chapter = nullptr;
        for (QTextBlock b = m_browser->document()->begin(); b.isValid(); b = b.next()) {
            const int level = b.blockFormat().headingLevel();
            if (level < 2 || level > 3)
                continue;
            QTreeWidgetItem *it = (level == 3 && chapter) ? new QTreeWidgetItem(chapter, {b.text()})
                                                          : new QTreeWidgetItem(m_toc, {b.text()});
            if (level == 2)
                chapter = it;
            it->setData(0, Qt::UserRole, b.blockNumber());
        }
        m_toc->expandAll();
        m_toc->setCurrentItem(nullptr);
        m_browser->verticalScrollBar()->setValue(0);
    }

    // Pictures are shrunk to the width of the page, never enlarged.
    void fitImages()
    {
        QTextDocument *doc = m_browser->document();
        const qreal maxWidth = m_browser->viewport()->width() - 2 * doc->documentMargin() - 24;
        struct Pic { int pos, len; QTextImageFormat fmt; };
        QList<Pic> pics;
        for (QTextBlock b = doc->begin(); b.isValid(); b = b.next())
            for (auto it = b.begin(); !it.atEnd(); ++it) {
                const QTextFragment f = it.fragment();
                const QTextImageFormat img = f.charFormat().toImageFormat();
                if (img.isValid())
                    pics.append({f.position(), f.length(), img});
            }
        QTextCursor c(doc);
        for (Pic &p : pics) {
            const QVariant data = m_browser->loadResource(QTextDocument::ImageResource, QUrl(p.fmt.name()));
            const QImage pic = data.typeId() == QMetaType::QImage ? data.value<QImage>()
                                                                  : QImage::fromData(data.toByteArray());
            if (pic.isNull())
                continue;
            const qreal w = std::min<qreal>(pic.width(), std::max<qreal>(maxWidth, 100));
            if (qFuzzyCompare(p.fmt.width(), w))
                continue;
            p.fmt.setWidth(w);
            p.fmt.setHeight(pic.height() * w / pic.width());
            c.setPosition(p.pos);
            c.setPosition(p.pos + p.len, QTextCursor::KeepAnchor);
            c.setCharFormat(p.fmt);
        }
    }

    bool eventFilter(QObject *o, QEvent *e) override
    {
        if (o == m_browser->viewport() && e->type() == QEvent::Resize)
            fitImages();
        return QDialog::eventFilter(o, e);
    }

    QTreeWidget *m_toc;
    QTextBrowser *m_browser;
    QComboBox *m_lang;
};

} // namespace

void MainWindow::showManual()
{
    ManualDialog d(this);
    d.exec();
}

void MainWindow::buildLanguageMenu(QMenu *view)
{
    QMenu *menu = view->addMenu(tr("&Language"));
    auto *group = new QActionGroup(menu);
    QList<Language> langs = availableLanguages();
    langs.prepend({QString(), tr("System Default")});
    const QString chosen = chosenLanguage();
    for (const Language &l : langs) {
        QAction *a = menu->addAction(l.name);
        a->setCheckable(true);
        a->setChecked(l.code == chosen);
        a->setActionGroup(group);
        if (l.code.isEmpty())
            menu->addSeparator();
        connect(a, &QAction::triggered, this, [this, code = l.code] {
            if (code == chosenLanguage())
                return;
            const QString before = currentLanguage();
            setChosenLanguage(code);
            if (currentLanguage() == before)
                return;
            QMessageBox box(QMessageBox::Information, tr("Language"),
                            tr("The new language is used from the next start of NetDraft."), QMessageBox::NoButton,
                            this);
            QPushButton *now = box.addButton(tr("Restart Now"), QMessageBox::AcceptRole);
            box.addButton(tr("Later"), QMessageBox::RejectRole);
            box.exec();
            if (box.clickedButton() != now || !maybeSave())
                return;
            const QString path = m_path;
            setWindowModified(false);
            for (Page &p : m_pages)
                p.undo->setClean();
            QStringList args;
            if (!path.isEmpty())
                args << path;
            // In an AppImage the binary lives in a temporary mount: start the AppImage itself.
            const QString appImage = qEnvironmentVariable("APPIMAGE");
            if (QProcess::startDetached(appImage.isEmpty() ? QApplication::applicationFilePath() : appImage, args))
                qApp->quit();
        });
    }
}

void MainWindow::buildHelpMenu()
{
    QMenu *help = menuBar()->addMenu(tr("&Help"));
    QAction *manual = help->addAction(tr("User &Manual"), this, &MainWindow::showManual);
    manual->setShortcut(QKeySequence::HelpContents);
    help->addSeparator();
    help->addAction(tr("&About NetDraft"), this, [this] {
        QMessageBox box(this);
        box.setWindowTitle(tr("About NetDraft"));
        box.setIconPixmap(QPixmap(QStringLiteral(":/resources/icons/netdraft-128.png")));
        box.setText(QStringLiteral("<h3>NetDraft %1</h3>").arg(QApplication::applicationVersion())
                    + tr("<p>Network diagrams, with notes, layers, inventory and your own shape libraries.</p>"
                         "<p>Free software under the GNU GPL, version 3 or later.</p>"));
        box.exec();
    });
    help->addAction(tr("About &Qt"), qApp, &QApplication::aboutQt);
}

} // namespace netd
