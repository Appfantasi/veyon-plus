#include "common/ChatPolicy.h"
#include "server/ChatPolicyStore.h"

#include <QTemporaryDir>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QtTest>

class ChatPolicyStoreTest final : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void persistsAllPolicyRulesAcrossRestart()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString path = directory.filePath(QStringLiteral("policy.sqlite"));

        {
            ChatPolicy policy;
            policy.setMode(ChatPolicy::Mode::Controlled);
            policy.setGroupsEnabled(false);
            policy.allowPair(QStringLiteral("student-01"), QStringLiteral("student-02"));
            policy.denyPair(QStringLiteral("student-03"), QStringLiteral("student-04"));
            policy.blockUser(QStringLiteral("student-05"));

            ChatPolicyStore store;
            QVERIFY2(store.openDatabase(path), qPrintable(store.databaseError()));
            QVERIFY2(store.load(&policy), qPrintable(store.databaseError()));
            QVERIFY2(store.save(policy), qPrintable(store.databaseError()));
        }

        {
            ChatPolicy restored;
            ChatPolicyStore store;
            QVERIFY2(store.openDatabase(path), qPrintable(store.databaseError()));
            QVERIFY2(store.load(&restored), qPrintable(store.databaseError()));
            QCOMPARE(restored.mode(), ChatPolicy::Mode::Controlled);
            QVERIFY(!restored.groupsEnabled());
            QVERIFY(restored.canStudentsChat(QStringLiteral("student-01"),
                                             QStringLiteral("student-02")));
            QVERIFY(!restored.canStudentsChat(QStringLiteral("student-03"),
                                              QStringLiteral("student-04")));
            QVERIFY(restored.isUserBlocked(QStringLiteral("student-05")));
            QVERIFY(!restored.canStudentsChat(QStringLiteral("student-05"),
                                              QStringLiteral("student-01")));
        }
    }

    void rejectsCorruptedPolicyInsteadOfResettingIt()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString path = directory.filePath(QStringLiteral("policy.sqlite"));
        {
            ChatPolicy initial;
            ChatPolicyStore store;
            QVERIFY(store.openDatabase(path));
            QVERIFY(store.load(&initial));
            QVERIFY(store.save(initial));
        }

        // Replace the persisted payload with malformed JSON using a separate SQLite connection.
        const QString connection = QStringLiteral("policy-corruption-test");
        {
            QSqlDatabase database = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connection);
            database.setDatabaseName(path);
            QVERIFY(database.open());
            QSqlQuery query(database);
            QVERIFY(query.exec(QStringLiteral(
                "UPDATE policy_state SET payload = '{broken' WHERE id = 1")));
            database.close();
        }
        QSqlDatabase::removeDatabase(connection);

        ChatPolicy restored;
        ChatPolicyStore store;
        QVERIFY(store.openDatabase(path));
        QVERIFY(!store.load(&restored));
        QVERIFY(!store.databaseError().isEmpty());
    }
};

QTEST_GUILESS_MAIN(ChatPolicyStoreTest)
#include "tst_chatpolicystore.moc"
