#include "common/ChatPolicy.h"
#include "server/ChatGroupStore.h"

#include <QtTest>
#include <QTemporaryDir>

class ChatGroupStoreTest final : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void createsGroupForUnblockedStudent()
    {
        ChatPolicy policy;
        ChatGroupStore groups(&policy);
        const QString id = groups.createGroup("student-1", "  Gruppo progetto  ");
        QVERIFY(!id.isEmpty());
        QVERIFY(groups.isMember(id, "student-1"));
        QCOMPARE(groups.memberIds(id), QStringList({QString("student-1")}));
    }

    void rejectsCreationWhenDisabledOrInvalid()
    {
        ChatPolicy policy;
        ChatGroupStore groups(&policy);
        policy.setGroupsEnabled(false);
        QVERIFY(groups.createGroup("student-1", "Classe").isEmpty());
        policy.setGroupsEnabled(true);
        QVERIFY(groups.createGroup("student-1", " ").isEmpty());
        policy.blockUser("student-2");
        QVERIFY(groups.createGroup("student-2", "Classe").isEmpty());
    }

    void onlyOwnerCanInviteAndMembersCanLeave()
    {
        ChatPolicy policy;
        ChatGroupStore groups(&policy);
        const QString id = groups.createGroup("student-1", "Gruppo");
        QVERIFY(groups.inviteMember(id, "student-1", "student-2"));
        QVERIFY(!groups.inviteMember(id, "student-2", "student-3"));
        QVERIFY(!groups.isMember(id, "student-2"));
        QCOMPARE(groups.pendingInvitationsForUser("student-2"), QStringList({id}));
        QVERIFY(groups.acceptInvitation(id, "student-2"));
        QVERIFY(groups.isMember(id, "student-2"));
        QVERIFY(groups.leaveGroup(id, "student-2"));
        QVERIFY(!groups.isMember(id, "student-2"));
        QVERIFY(!groups.leaveGroup(id, "student-1"));
    }

    void invitationsCanBeDeclinedAndCannotBeAcceptedByAnotherUser()
    {
        ChatPolicy policy;
        ChatGroupStore groups(&policy);
        const QString id = groups.createGroup("owner", "Classe");
        QVERIFY(groups.inviteMember(id, "owner", "student-1"));
        QVERIFY(!groups.acceptInvitation(id, "student-2"));
        QVERIFY(groups.declineInvitation(id, "student-1"));
        QVERIFY(groups.pendingInvitationsForUser("student-1").isEmpty());
        QVERIFY(!groups.acceptInvitation(id, "student-1"));
    }

    void administratorCanRemoveMemberButNotOwner()
    {
        ChatPolicy policy;
        ChatGroupStore groups(&policy);
        const QString id = groups.createGroup("owner", "Classe");
        QVERIFY(groups.inviteMember(id, "owner", "student-1"));
        QVERIFY(groups.acceptInvitation(id, "student-1"));
        QVERIFY(!groups.removeMemberByAdministrator(id, "owner"));
        QVERIFY(groups.removeMemberByAdministrator(id, "student-1"));
        QVERIFY(!groups.isMember(id, "student-1"));
        QVERIFY(!groups.removeMemberByAdministrator(id, "student-1"));
    }

    void persistsGroupsMembersAndInvitationsAcrossRestart()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString path = directory.filePath(QStringLiteral("groups.sqlite"));
        ChatPolicy policy;
        QString groupId;
        {
            ChatGroupStore groups(&policy);
            QVERIFY(groups.openDatabase(path));
            groupId = groups.createGroup("owner", "Persistent class");
            QVERIFY(!groupId.isEmpty());
            QVERIFY(groups.inviteMember(groupId, "owner", "student-pending"));
            QVERIFY(groups.inviteMember(groupId, "owner", "student-member"));
            QVERIFY(groups.acceptInvitation(groupId, "student-member"));
        }
        {
            ChatGroupStore groups(&policy);
            QVERIFY(groups.openDatabase(path));
            QVERIFY(groups.contains(groupId));
            QVERIFY(groups.isMember(groupId, "owner"));
            QVERIFY(groups.isMember(groupId, "student-member"));
            QVERIFY(!groups.isMember(groupId, "student-pending"));
            QCOMPARE(groups.pendingInvitationsForUser("student-pending"), QStringList({groupId}));
        }
    }

    void appliesPrivateChatPolicyToEveryGroupRecipient()
    {
        ChatPolicy policy;
        ChatGroupStore groups(&policy);
        const QString id = groups.createGroup("student-1", "Gruppo");
        QVERIFY(groups.inviteMember(id, "student-1", "student-2"));
        QVERIFY(groups.inviteMember(id, "student-1", "student-3"));
        QVERIFY(groups.acceptInvitation(id, "student-2"));
        QVERIFY(groups.acceptInvitation(id, "student-3"));
        policy.setMode(ChatPolicy::Mode::Controlled);
        policy.allowPair("student-1", "student-2");
        QCOMPARE(groups.eligibleRecipients(id, "student-1"),
                 QStringList({QString("student-2")}));
        policy.blockUser("student-1");
        QVERIFY(groups.eligibleRecipients(id, "student-1").isEmpty());
    }

    void disablingGroupsStopsDeliveryAndOwnerCanDelete()
    {
        ChatPolicy policy;
        ChatGroupStore groups(&policy);
        const QString id = groups.createGroup("teacher", "Classe");
        QVERIFY(!groups.deleteGroup(id, "student-1"));
        policy.setGroupsEnabled(false);
        QVERIFY(groups.eligibleRecipients(id, "teacher").isEmpty());
        QVERIFY(groups.deleteGroup(id, "teacher"));
        QVERIFY(!groups.contains(id));
    }
};

QTEST_GUILESS_MAIN(ChatGroupStoreTest)
#include "tst_chatgroups.moc"
