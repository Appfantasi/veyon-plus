#include "common/ChatPolicy.h"

#include <QtTest>

class ChatPolicyTest final : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void freeModeAllowsStudentsInBothDirections()
    {
        ChatPolicy policy;
        QVERIFY(policy.canStudentsChat("student-2", "student-3"));
        QVERIFY(policy.canStudentsChat("student-3", "student-2"));
    }

    void controlledModeRequiresAnAuthorizedPair()
    {
        ChatPolicy policy;
        policy.setMode(ChatPolicy::Mode::Controlled);
        QVERIFY(!policy.canStudentsChat("student-2", "student-3"));

        policy.allowPair("student-2", "student-3");
        QVERIFY(policy.canStudentsChat("student-2", "student-3"));
        QVERIFY(policy.canStudentsChat("student-3", "student-2"));
    }

    void deniedPairOverridesFreeMode()
    {
        ChatPolicy policy;
        policy.denyPair("student-2", "student-3");
        QVERIFY(!policy.canStudentsChat("student-2", "student-3"));
        QVERIFY(!policy.canStudentsChat("student-3", "student-2"));
    }

    void revokingPairRemovesControlledAuthorization()
    {
        ChatPolicy policy;
        policy.setMode(ChatPolicy::Mode::Controlled);
        policy.allowPair("student-2", "student-3");
        policy.revokePair("student-3", "student-2");
        QVERIFY(!policy.canStudentsChat("student-2", "student-3"));
    }

    void blockedUserCannotSendOrReceive()
    {
        ChatPolicy policy;
        policy.blockUser("student-2");
        QVERIFY(!policy.canStudentsChat("student-2", "student-3"));
        QVERIFY(!policy.canStudentsChat("student-3", "student-2"));
        policy.unblockUser("student-2");
        QVERIFY(policy.canStudentsChat("student-2", "student-3"));
    }

    void blockedModeDeniesAllStudentPairs()
    {
        ChatPolicy policy;
        policy.setMode(ChatPolicy::Mode::Blocked);
        policy.allowPair("student-2", "student-3");
        QVERIFY(!policy.canStudentsChat("student-2", "student-3"));
    }

    void invalidPairsAreRejected()
    {
        ChatPolicy policy;
        policy.setMode(ChatPolicy::Mode::Controlled);
        policy.allowPair("student-2", "student-2");
        policy.allowPair(QString(), "student-3");
        QVERIFY(!policy.canStudentsChat("student-2", "student-2"));
        QVERIFY(!policy.canStudentsChat("student-2", "student-3"));
    }
};

QTEST_GUILESS_MAIN(ChatPolicyTest)
#include "tst_chatpolicy.moc"
