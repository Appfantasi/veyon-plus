#include "../src/server/ChatAccountStore.h"

#include <QTemporaryDir>
#include <QtTest>

class ChatAccountStoreTest final : public QObject
{
    Q_OBJECT
private slots:
    void storesAndVerifiesAccounts();
};

void ChatAccountStoreTest::storesAndVerifiesAccounts()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString databasePath = directory.filePath(QStringLiteral("accounts.sqlite"));

    {
        ChatAccountStore store;
        QVERIFY2(store.openDatabase(databasePath), qPrintable(store.databaseError()));
        QVERIFY2(store.addAccount(QStringLiteral("Docente"),
                                  QStringLiteral("Correct-Horse-Battery-42!"), true),
                 qPrintable(store.databaseError()));
        QVERIFY(!store.addAccount(QStringLiteral("DOCENTE"),
                                   QStringLiteral("Another-Password-42!"), true));

        const auto teacher = store.authenticate(
            QStringLiteral("DOCENTE"), QStringLiteral("Correct-Horse-Battery-42!"));
        QCOMPARE(teacher.userId, QStringLiteral("docente"));
        QVERIFY(teacher.administrator);

        QVERIFY(store.authenticate(QStringLiteral("docente"),
                                   QStringLiteral("wrong-password")).userId.isEmpty());
        QVERIFY(!store.addAccount(QStringLiteral("short"), QStringLiteral("short"), false));
    }

    {
        ChatAccountStore reopened;
        QVERIFY2(reopened.openDatabase(databasePath), qPrintable(reopened.databaseError()));
        const auto teacher = reopened.authenticate(
            QStringLiteral("docente"), QStringLiteral("Correct-Horse-Battery-42!"));
        QCOMPARE(teacher.userId, QStringLiteral("docente"));
        QVERIFY(teacher.administrator);
    }
}

QTEST_GUILESS_MAIN(ChatAccountStoreTest)
#include "tst_chataccounts.moc"
