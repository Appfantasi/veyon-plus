#include "common/ChatPolicy.h"
#include "server/ChatRouter.h"

#include <QtTest>

class ChatRouterTest final : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void deliversOnlyToOnlineAuthorizedRecipient()
    {
        ChatPolicy policy;
        policy.setMode(ChatPolicy::Mode::Controlled);
        policy.allowPair("student-2", "student-3");

        ChatRouter router;
        router.setPolicy(&policy);
        ChatMessage received;
        router.registerSession("student-3", [&received](const ChatMessage& message) {
            received = message;
        });

        QCOMPARE(router.routeStudentMessage("student-2", "student-3",
                                             "msg-1", "Ciao"), ChatRouter::Result::Delivered);
        QCOMPARE(received.senderId, QString("student-2"));
        QCOMPARE(received.recipientId, QString("student-3"));
        QCOMPARE(received.body, QString("Ciao"));
    }

    void rejectsForgedOrUnauthorizedSender()
    {
        ChatPolicy policy;
        policy.setMode(ChatPolicy::Mode::Controlled);
        ChatRouter router;
        router.setPolicy(&policy);
        int deliveries = 0;
        router.registerSession("student-3", [&deliveries](const ChatMessage&) { ++deliveries; });

        QCOMPARE(router.routeStudentMessage("student-2", "student-3",
                                             "msg-1", "Ciao"), ChatRouter::Result::NotAuthorized);
        QCOMPARE(deliveries, 0);
    }

    void reportsOfflineRecipient()
    {
        ChatPolicy policy;
        ChatRouter router;
        router.setPolicy(&policy);
        QCOMPARE(router.routeStudentMessage("student-2", "student-3",
                                             "msg-1", "Ciao"), ChatRouter::Result::RecipientOffline);
    }

    void rejectsInvalidMessages()
    {
        ChatPolicy policy;
        ChatRouter router;
        router.setPolicy(&policy);
        QCOMPARE(router.routeStudentMessage("", "student-3",
                                             "msg-1", "Ciao"), ChatRouter::Result::SenderNotAuthenticated);
        QCOMPARE(router.routeStudentMessage("student-2", "student-2",
                                             "msg-2", "Ciao"), ChatRouter::Result::InvalidMessage);
        QCOMPARE(router.routeStudentMessage("student-2", "student-3",
                                             "msg-3", QString(ChatMessage::MaxBodyLength + 1, QLatin1Char('x'))),
                 ChatRouter::Result::InvalidMessage);
    }

    void disconnectRemovesRecipientSession()
    {
        ChatPolicy policy;
        ChatRouter router;
        router.setPolicy(&policy);
        router.registerSession("student-3", [](const ChatMessage&) {});
        QVERIFY(router.isOnline("student-3"));
        router.unregisterSession("student-3");
        QVERIFY(!router.isOnline("student-3"));
        QCOMPARE(router.routeStudentMessage("student-2", "student-3",
                                             "msg-1", "Ciao"), ChatRouter::Result::RecipientOffline);
    }

    void onlineRosterIsSortedAndTracksSessions()
    {
        ChatRouter router;
        router.registerSession("student-10", [](const ChatMessage&) {});
        router.registerSession("student-2", [](const ChatMessage&) {});
        router.registerSession("Teacher", [](const ChatMessage&) {});

        QCOMPARE(router.onlineUserIds(),
                 QStringList({QString("student-10"), QString("student-2"), QString("Teacher")}));

        router.unregisterSession("student-2");
        QCOMPARE(router.onlineUserIds(),
                 QStringList({QString("student-10"), QString("Teacher")}));
    }

    void ignoresInvalidOnlineSessions()
    {
        ChatRouter router;
        router.registerSession("", [](const ChatMessage&) {});
        router.registerSession("   ", [](const ChatMessage&) {});
        router.registerSession("student-1", ChatRouter::Delivery{});

        QVERIFY(router.onlineUserIds().isEmpty());
    }
};

QTEST_GUILESS_MAIN(ChatRouterTest)
#include "tst_chatrouter.moc"