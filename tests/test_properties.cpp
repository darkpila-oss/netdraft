// SPDX-License-Identifier: GPL-3.0-or-later
#include "app/LabelEdit.h"
#include "app/PropertiesPanel.h"
#include "canvas/DiagramScene.h"
#include "canvas/NodeItem.h"

#include <QSignalSpy>
#include <QTest>
#include <QUndoStack>

using namespace netd;

class TestProperties : public QObject {
    Q_OBJECT

    static Document oneDevice(const QString &label)
    {
        Document doc;
        Node a; a.id = "a"; a.stencilId = "generic/router"; a.label = label;
        doc.nodes << a;
        return doc;
    }

private slots:
    void labelOnTwoLines()
    {
        QUndoStack undo;
        DiagramScene scene(&undo);
        scene.loadDocument(oneDevice("NanoT4-1"));
        PropertiesPanel panel(&scene);
        panel.resize(300, 500);
        panel.show();
        scene.itemById("a")->setSelected(true);
        auto *edit = panel.findChild<LabelEdit *>();
        QVERIFY(edit);
        const int oneLineHeight = edit->height();
        auto label = [&] { return scene.toDocument().nodes[0].label; };

        edit->moveCursor(QTextCursor::End);
        QTest::keyClick(edit, Qt::Key_Return, Qt::ShiftModifier);
        QTest::keyClicks(edit, "50.208");
        QVERIFY(edit->height() > oneLineHeight);
        // The first line is still in view.
        QCoreApplication::processEvents();
        QVERIFY(edit->cursorRect().bottom() <= edit->viewport()->height());
        QVERIFY(edit->cursorForPosition(QPoint(1, 5)).blockNumber() == 0);
        QCOMPARE(label(), QString("NanoT4-1"));   // not confirmed yet
        QTest::keyClick(edit, Qt::Key_Return);
        QCOMPARE(label(), QString("NanoT4-1\n50.208"));
        panel.grab().save("/home/user/demo/panel.png"); QCOMPARE(undo.count(), 1);
        QTest::keyClick(edit, Qt::Key_Return);    // nothing new to confirm
        QCOMPARE(undo.count(), 1);

        // A line break left at the end is dropped.
        QTest::keyClick(edit, Qt::Key_Return, Qt::ShiftModifier);
        QTest::keyClick(edit, Qt::Key_Return);
        QCOMPARE(label(), QString("NanoT4-1\n50.208"));

        undo.undo();
        QCOMPARE(label(), QString("NanoT4-1"));
        QCOMPARE(edit->text(), QString("NanoT4-1"));
        QCOMPARE(edit->height(), oneLineHeight);
    }

    // Selecting a device and leaving the field must not change its label, even
    // with characters the editor cannot hold.
    void untouchedLabelStays()
    {
        const QString odd = QStringLiteral("SW\u00a01\r\n10.0.0.2\n");
        QUndoStack undo;
        DiagramScene scene(&undo);
        scene.loadDocument(oneDevice(odd));
        PropertiesPanel panel(&scene);
        scene.itemById("a")->setSelected(true);
        QTest::keyClick(panel.findChild<LabelEdit *>(), Qt::Key_Return);
        QCOMPARE(undo.count(), 0);
        QCOMPARE(scene.toDocument().nodes[0].label, odd);
    }
};

QTEST_MAIN(TestProperties)
#include "test_properties.moc"
