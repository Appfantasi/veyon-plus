#include "ChatGroupStore.h"

#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QVariant>
#include <QUuid>
#include <algorithm>

ChatGroupStore::ChatGroupStore(const ChatPolicy* policy) : m_policy(policy) {}

ChatGroupStore::~ChatGroupStore()
{
    if (m_connectionName.isEmpty()) return;
    {
        QSqlDatabase db = QSqlDatabase::database(m_connectionName, false);
        if (db.isValid()) db.close();
    }
    QSqlDatabase::removeDatabase(m_connectionName);
}

void ChatGroupStore::setPolicy(const ChatPolicy* policy) noexcept { m_policy = policy; }
bool ChatGroupStore::databaseReady() const noexcept { return m_databaseReady; }
QString ChatGroupStore::databaseError() const { return m_databaseError; }
void ChatGroupStore::setDatabaseError(const QString& error) { m_databaseError = error; }

bool ChatGroupStore::openDatabase(const QString& filePath)
{
    if (m_databaseReady || filePath.trimmed().isEmpty()) {
        setDatabaseError(QStringLiteral("database_already_open_or_invalid_path"));
        return false;
    }
    m_connectionName = QStringLiteral("lan-chat-groups-%1").arg(QUuid::createUuid().toString(QUuid::WithoutBraces));
    QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), m_connectionName);
    db.setDatabaseName(filePath);
    db.setConnectOptions(QStringLiteral("QSQLITE_BUSY_TIMEOUT=5000"));
    if (!db.open()) {
        setDatabaseError(db.lastError().text());
        return false;
    }
    QSqlQuery query(db);
    const QStringList schema{
        QStringLiteral("PRAGMA foreign_keys = ON"),
        QStringLiteral("CREATE TABLE IF NOT EXISTS chat_groups (id TEXT PRIMARY KEY, name TEXT NOT NULL, owner_id TEXT NOT NULL)"),
        QStringLiteral("CREATE TABLE IF NOT EXISTS chat_group_members (group_id TEXT NOT NULL, user_id TEXT NOT NULL, PRIMARY KEY(group_id,user_id), FOREIGN KEY(group_id) REFERENCES chat_groups(id) ON DELETE CASCADE)"),
        QStringLiteral("CREATE TABLE IF NOT EXISTS chat_group_invitations (group_id TEXT NOT NULL, user_id TEXT NOT NULL, PRIMARY KEY(group_id,user_id), FOREIGN KEY(group_id) REFERENCES chat_groups(id) ON DELETE CASCADE)")
    };
    for (const QString& statement : schema) {
        if (!query.exec(statement)) {
            setDatabaseError(query.lastError().text());
            db.close();
            return false;
        }
    }
    m_databaseReady = true;
    if (!load()) {
        m_databaseReady = false;
        db.close();
        return false;
    }
    return true;
}

bool ChatGroupStore::load()
{
    QSqlDatabase db = QSqlDatabase::database(m_connectionName);
    QHash<QString, Group> groups;
    QHash<QString, QSet<QString>> invitations;
    QSqlQuery q(db);
    if (!q.exec(QStringLiteral("SELECT id,name,owner_id FROM chat_groups"))) {
        setDatabaseError(q.lastError().text()); return false;
    }
    while (q.next()) {
        Group g;
        g.id=q.value(0).toString(); g.name=q.value(1).toString(); g.ownerId=q.value(2).toString();
        if (g.id.isEmpty() || g.ownerId.isEmpty()) { setDatabaseError(QStringLiteral("invalid_group_row")); return false; }
        g.members.insert(g.ownerId);
        groups.insert(g.id,g);
    }
    if (!q.exec(QStringLiteral("SELECT group_id,user_id FROM chat_group_members"))) {
        setDatabaseError(q.lastError().text()); return false;
    }
    while (q.next()) {
        auto it=groups.find(q.value(0).toString());
        if (it!=groups.end() && !q.value(1).toString().isEmpty()) it->members.insert(q.value(1).toString());
    }
    if (!q.exec(QStringLiteral("SELECT group_id,user_id FROM chat_group_invitations"))) {
        setDatabaseError(q.lastError().text()); return false;
    }
    while (q.next()) {
        const QString gid=q.value(0).toString(), uid=q.value(1).toString();
        if (groups.contains(gid) && !uid.isEmpty()) invitations[gid].insert(uid);
    }
    m_groups=std::move(groups); m_pendingInvitations=std::move(invitations);
    setDatabaseError({});
    return true;
}

bool ChatGroupStore::persist()
{
    if (!m_databaseReady) return true;
    QSqlDatabase db=QSqlDatabase::database(m_connectionName);
    if (!db.transaction()) { setDatabaseError(db.lastError().text()); return false; }
    QSqlQuery q(db);
    const QStringList deletes{QStringLiteral("DELETE FROM chat_group_invitations"),
                              QStringLiteral("DELETE FROM chat_group_members"),
                              QStringLiteral("DELETE FROM chat_groups")};
    for (const QString& sql:deletes) if(!q.exec(sql)) { setDatabaseError(q.lastError().text()); db.rollback(); return false; }
    for (const Group& g:m_groups) {
        q.prepare(QStringLiteral("INSERT INTO chat_groups(id,name,owner_id) VALUES(?,?,?)"));
        q.addBindValue(g.id); q.addBindValue(g.name); q.addBindValue(g.ownerId);
        if(!q.exec()) { setDatabaseError(q.lastError().text()); db.rollback(); return false; }
        for(const QString& member:g.members) {
            if(member==g.ownerId) continue;
            q.prepare(QStringLiteral("INSERT INTO chat_group_members(group_id,user_id) VALUES(?,?)"));
            q.addBindValue(g.id); q.addBindValue(member);
            if(!q.exec()) { setDatabaseError(q.lastError().text()); db.rollback(); return false; }
        }
    }
    for(auto it=m_pendingInvitations.cbegin();it!=m_pendingInvitations.cend();++it)
        for(const QString& user:it.value()) {
            if(!m_groups.contains(it.key())) continue;
            q.prepare(QStringLiteral("INSERT INTO chat_group_invitations(group_id,user_id) VALUES(?,?)"));
            q.addBindValue(it.key()); q.addBindValue(user);
            if(!q.exec()) { setDatabaseError(q.lastError().text()); db.rollback(); return false; }
        }
    if(!db.commit()) { setDatabaseError(db.lastError().text()); db.rollback(); return false; }
    setDatabaseError({});
    return true;
}

QString ChatGroupStore::createGroup(const QString& ownerId,const QString& name)
{
    const QString owner=ownerId.trimmed(), cleanName=name.trimmed();
    if(!m_policy||!m_policy->groupsEnabled()||owner.isEmpty()||m_policy->isUserBlocked(owner)||cleanName.isEmpty()||cleanName.size()>64)return {};
    Group g; g.id=QUuid::createUuid().toString(QUuid::WithoutBraces);g.name=cleanName;g.ownerId=owner;g.members.insert(owner);
    m_groups.insert(g.id,g); if(!persist()){m_groups.remove(g.id);return {};} return g.id;
}
bool ChatGroupStore::inviteMember(const QString& groupId,const QString& requesterId,const QString& memberId)
{
    auto it=m_groups.find(groupId);const QString member=memberId.trimmed();
    if(it==m_groups.end()||it->ownerId!=requesterId||member.isEmpty()||member==requesterId||!m_policy||!m_policy->groupsEnabled()||m_policy->isUserBlocked(member)||it->members.contains(member)||m_pendingInvitations[groupId].contains(member))return false;
    m_pendingInvitations[groupId].insert(member);if(!persist()){m_pendingInvitations[groupId].remove(member);return false;}return true;
}
bool ChatGroupStore::acceptInvitation(const QString& groupId,const QString& userId)
{
    auto it=m_groups.find(groupId);auto pending=m_pendingInvitations.find(groupId);
    if(!m_policy||!m_policy->groupsEnabled()||it==m_groups.end()||pending==m_pendingInvitations.end()||userId.trimmed().isEmpty()||!pending->contains(userId)||m_policy->isUserBlocked(userId))return false;
    pending->remove(userId);if(pending->isEmpty())m_pendingInvitations.erase(pending);it->members.insert(userId);
    if(!persist()){it->members.remove(userId);m_pendingInvitations[groupId].insert(userId);return false;}return true;
}
bool ChatGroupStore::declineInvitation(const QString& groupId,const QString& userId)
{
    auto p=m_pendingInvitations.find(groupId);if(p==m_pendingInvitations.end()||!p->contains(userId))return false;
    p->remove(userId);if(p->isEmpty())m_pendingInvitations.erase(p);
    if(!persist()){m_pendingInvitations[groupId].insert(userId);return false;}return true;
}
QStringList ChatGroupStore::pendingInvitationsForUser(const QString& userId)const
{
    QStringList ids;for(auto it=m_pendingInvitations.cbegin();it!=m_pendingInvitations.cend();++it)if(it->contains(userId)&&m_groups.contains(it.key()))ids.append(it.key());ids.sort();return ids;
}
QString ChatGroupStore::ownerId(const QString& id)const{auto it=m_groups.constFind(id);return it==m_groups.cend()?QString():it->ownerId;}
bool ChatGroupStore::leaveGroup(const QString& id,const QString& user)
{
    auto it=m_groups.find(id);if(it==m_groups.end()||user.isEmpty()||!it->members.contains(user)||it->ownerId==user)return false;
    it->members.remove(user);if(!persist()){it->members.insert(user);return false;}return true;
}
bool ChatGroupStore::deleteGroup(const QString& id,const QString& requester)
{
    auto it=m_groups.find(id);if(it==m_groups.end()||it->ownerId!=requester)return false;
    Group backup=*it;const auto pending=m_pendingInvitations.value(id);m_groups.remove(id);m_pendingInvitations.remove(id);
    if(!persist()){m_groups.insert(id,backup);if(!pending.isEmpty())m_pendingInvitations.insert(id,pending);return false;}return true;
}
bool ChatGroupStore::contains(const QString& id)const{return m_groups.contains(id);}
bool ChatGroupStore::isMember(const QString& id,const QString& user)const{auto it=m_groups.constFind(id);return it!=m_groups.cend()&&it->members.contains(user);}
QStringList ChatGroupStore::memberIds(const QString& id)const
{
    auto it=m_groups.constFind(id);if(it==m_groups.cend())return {};QStringList members=it->members.values();
    std::sort(members.begin(),members.end(),[](const QString&a,const QString&b){return a.compare(b,Qt::CaseInsensitive)<0;});return members;
}
QList<ChatGroupStore::Group> ChatGroupStore::allGroups()const
{
    QList<Group> result=m_groups.values();std::sort(result.begin(),result.end(),[](const Group&a,const Group&b){return a.name.compare(b.name,Qt::CaseInsensitive)<0;});return result;
}
bool ChatGroupStore::removeMemberByAdministrator(const QString& id,const QString& member)
{
    auto it=m_groups.find(id);if(it==m_groups.end()||member.trimmed().isEmpty()||member==it->ownerId||!it->members.contains(member))return false;
    it->members.remove(member);if(!persist()){it->members.insert(member);return false;}return true;
}
QStringList ChatGroupStore::groupIdsForUser(const QString& user)const
{
    QStringList ids;for(auto it=m_groups.cbegin();it!=m_groups.cend();++it)if(it->members.contains(user))ids.append(it.key());ids.sort();return ids;
}
QStringList ChatGroupStore::eligibleRecipients(const QString& id,const QString& sender)const
{
    auto it=m_groups.constFind(id);if(it==m_groups.cend()||!m_policy||!m_policy->groupsEnabled()||!it->members.contains(sender)||m_policy->isUserBlocked(sender))return {};
    QStringList recipients;for(const QString& member:it->members)if(member!=sender&&m_policy->canStudentsChat(sender,member))recipients.append(member);
    std::sort(recipients.begin(),recipients.end(),[](const QString&a,const QString&b){return a.compare(b,Qt::CaseInsensitive)<0;});return recipients;
}
