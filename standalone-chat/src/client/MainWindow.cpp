#include "MainWindow.h"

#include <QCheckBox>
#include <QComboBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QGroupBox>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QJsonArray>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QStackedWidget>
#include <QTabWidget>
#include <QVBoxLayout>
#include <QWidget>

MainWindow::MainWindow(QWidget* parent)
    : QMainWindow(parent)
{
    setWindowTitle(tr("LAN Chat - Comunicazione di classe"));
    resize(980, 700);
    m_pages = new QStackedWidget(this);
    m_pages->addWidget(createLoginPage());
    m_pages->addWidget(createChatPage());
    setCentralWidget(m_pages);

    connect(&m_client, &ChatClient::connected, this, [this] {
        appendStatus(tr("Connessione TLS protetta stabilita."));
        login();
    });
    connect(&m_client, &ChatClient::loginCompleted, this,
            [this](bool ok, const QString& userId, bool admin, const QString& error) {
        if (!ok) {
            QMessageBox::warning(this, tr("Accesso non riuscito"), error);
            return;
        }
        m_identity->setText(tr("Connesso: %1%2").arg(userId, admin ? tr(" (docente)") : tr(" (studente)")));
        m_pages->setCurrentIndex(1);
        if (admin) {
            auto* tabs = qobject_cast<QTabWidget*>(m_pages->widget(1));
            if (tabs && tabs->count() == 1) tabs->addTab(createAdminPanel(), tr("Amministrazione docente"));
            m_client.sendAdminCommand(QStringLiteral("admin_groups_list"));
        }
        appendStatus(tr("Accesso effettuato."));
    });
    connect(&m_client, &ChatClient::messageReceived, this,
            [this](const QString& sender, const QString& body) {
        appendStatus(tr("[Privata] %1: %2").arg(sender, body));
    });
    connect(&m_client, &ChatClient::groupMessageReceived, this,
            [this](const QString& groupId, const QString& sender, const QString& body) {
        appendStatus(tr("[Gruppo %1] %2: %3").arg(groupId.left(8), sender, body));
    });
    connect(&m_client, &ChatClient::groupInvitationReceived, this,
            [this](const QString& groupId, const QString& ownerId) {
        const auto answer = QMessageBox::question(
            this, tr("Invito a un gruppo"),
            tr("%1 ti invita al gruppo %2. Vuoi accettare?").arg(ownerId, groupId.left(8)),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes);
        if (answer == QMessageBox::Yes)
            m_client.acceptGroupInvitation(groupId);
        else
            m_client.declineGroupInvitation(groupId);
    });
    connect(&m_client, &ChatClient::groupSnapshotReceived, this,
            [this](const QStringList& ids) {
        if (!m_group) return;
        m_group->clear();
        for (const QString& id : ids) addGroupToList(id);
        appendStatus(tr("Elenco gruppi sincronizzato (%1).").arg(ids.size()));
    });
    connect(&m_client, &ChatClient::groupMemberAdded, this,
            [this](const QString& groupId, const QString& memberId) {
        appendStatus(tr("%1 è entrato nel gruppo %2.").arg(memberId, groupId.left(8)));
    });
    connect(&m_client, &ChatClient::groupOperationCompleted, this,
            [this](const QString& operation, bool ok, const QString& detail,
                   const QString& groupId, const QStringList& members) {
        appendStatus(tr("%1: %2 (%3)").arg(operation, ok ? tr("OK") : tr("Rifiutato"), detail));
        if (ok && !groupId.isEmpty()) {
            if (operation == QStringLiteral("group_create")
                || operation == QStringLiteral("group_invite_accept"))
                addGroupToList(groupId);
            if (operation == QStringLiteral("group_leave") || operation == QStringLiteral("group_delete"))
                m_group->removeItem(m_group->findData(groupId));
            if (!members.isEmpty())
                appendStatus(tr("Membri del gruppo: %1").arg(members.join(QStringLiteral(", "))));
        }
    });
    connect(&m_client, &ChatClient::administratorGroupsReceived, this, [this](const QJsonArray& groups) {
        if (!m_adminGroup || !m_adminGroupMember) return;
        m_adminGroup->clear();
        m_adminGroupMember->clear();
        for (const QJsonValue& value : groups) {
            const QJsonObject group = value.toObject();
            const QString id = group.value(QStringLiteral("group_id")).toString();
            const QString name = group.value(QStringLiteral("name")).toString();
            const QString owner = group.value(QStringLiteral("owner_id")).toString();
            QStringList members;
            for (const QJsonValue& member : group.value(QStringLiteral("members")).toArray()) members.append(member.toString());
            m_adminGroup->addItem(QStringLiteral("%1 (%2) — %3").arg(name, id.left(8), owner), id);
            m_adminGroup->setItemData(m_adminGroup->count()-1, members, Qt::UserRole+1);
        }
        if (m_adminGroup->count()) m_adminGroup->setCurrentIndex(0);
        appendStatus(tr("Elenco gruppi aggiornato: %1 gruppi.").arg(groups.size()));
    });
    connect(&m_client, &ChatClient::groupRemovedByAdministrator, this, [this](const QString& id) {
        if (m_group) { const int index=m_group->findData(id); if(index>=0)m_group->removeItem(index); }
        if (m_adminGroup) { const int index=m_adminGroup->findData(id); if(index>=0)m_adminGroup->removeItem(index); }
    });
    connect(&m_client, &ChatClient::presenceUpdated, this, [this](const QStringList& users) {
        refreshRoster(users);
        if (!m_groupMember) return;
        const QString previous = m_groupMember->currentData().toString();
        m_groupMember->clear();
        for (const QString& id : users) {
            if (id != m_client.userId()) m_groupMember->addItem(id, id);
        }
        const int index = m_groupMember->findData(previous);
        if (index >= 0) m_groupMember->setCurrentIndex(index);
    });
    connect(&m_client, &ChatClient::operationCompleted, this,
            [this](const QString& operation, bool ok, const QString& detail) {
        appendStatus(tr("%1: %2 (%3)").arg(operation, ok ? tr("OK") : tr("Rifiutato"), detail));
        if (ok && (operation == QStringLiteral("admin_group_member_remove")
                   || operation == QStringLiteral("admin_group_delete")))
            m_client.sendAdminCommand(QStringLiteral("admin_groups_list"));
    });
    connect(&m_client, &ChatClient::connectionError, this,
            [this](const QString& error) { appendStatus(tr("Errore: %1").arg(error)); });
}

QWidget* MainWindow::createLoginPage()
{
    auto* page = new QWidget;
    auto* form = new QFormLayout(page);
    auto* intro = new QLabel(tr("Client indipendente per la rete locale della classe. La connessione richiede TLS e un certificato CA attendibile."));
    intro->setWordWrap(true);
    form->addRow(intro);
    m_host = new QLineEdit;
    m_host->setPlaceholderText(tr("IP del PC docente o del server"));
    m_port = new QLineEdit(QStringLiteral("38473"));
    m_caPath = new QLineEdit;
    auto* browse = new QPushButton(tr("Sfoglia..."));
    auto* certRow = new QWidget;
    auto* certLayout = new QHBoxLayout(certRow);
    certLayout->setContentsMargins(0,0,0,0);
    certLayout->addWidget(m_caPath);
    certLayout->addWidget(browse);
    m_username = new QLineEdit;
    m_password = new QLineEdit;
    m_password->setEchoMode(QLineEdit::Password);
    form->addRow(tr("Indirizzo server:"), m_host);
    form->addRow(tr("Porta:"), m_port);
    form->addRow(tr("Certificato CA:"), certRow);
    form->addRow(tr("Utente:"), m_username);
    form->addRow(tr("Password:"), m_password);
    auto* connectButton = new QPushButton(tr("Connetti e accedi"));
    form->addRow(connectButton);
    connect(browse, &QPushButton::clicked, this, [this] {
        const QString path = QFileDialog::getOpenFileName(this, tr("Seleziona certificato CA"), {}, tr("Certificati (*.pem *.crt *.cer);;Tutti i file (*)"));
        if (!path.isEmpty()) m_caPath->setText(path);
    });
    connect(connectButton, &QPushButton::clicked, this, [this] {
        bool ok = false;
        const uint port = m_port->text().toUInt(&ok);
        if (!ok || port == 0 || port > 65535 || m_host->text().trimmed().isEmpty()
            || m_username->text().trimmed().isEmpty() || m_password->text().isEmpty()) {
            QMessageBox::warning(this, tr("Dati mancanti"), tr("Inserire server, porta, utente e password validi."));
            return;
        }
        m_client.connectToServer(m_host->text(), static_cast<quint16>(port), m_caPath->text());
    });
    return page;
}

QWidget* MainWindow::createChatPage()
{
    auto* page = new QWidget;
    auto* layout = new QVBoxLayout(page);
    m_identity = new QLabel;
    layout->addWidget(m_identity);

    auto* privateGroup = new QGroupBox(tr("Chat privata"));
    auto* privateLayout = new QHBoxLayout(privateGroup);
    m_recipient = new QComboBox;
    m_recipient->setMinimumWidth(180);
    m_recipient->setPlaceholderText(tr("Studente online"));
    m_message = new QLineEdit;
    m_message->setPlaceholderText(tr("Scrivi un messaggio privato..."));
    auto* sendPrivate = new QPushButton(tr("Invia"));
    privateLayout->addWidget(m_recipient);
    privateLayout->addWidget(m_message, 1);
    privateLayout->addWidget(sendPrivate);
    layout->addWidget(privateGroup);
    connect(sendPrivate, &QPushButton::clicked, this, [this] {
        const QString recipientId = m_recipient->currentData().toString();
        if (recipientId.isEmpty() || m_message->text().trimmed().isEmpty()) {
            QMessageBox::information(this, tr("Destinatario mancante"), tr("Selezionare uno studente online e scrivere un messaggio."));
            return;
        }
        m_client.sendPrivateMessage(recipientId, m_message->text());
        appendStatus(tr("Io → %1: %2").arg(recipientId, m_message->text()));
        m_message->clear();
    });
    connect(m_message, &QLineEdit::returnPressed, sendPrivate, &QPushButton::click);

    auto* groupBox = new QGroupBox(tr("Chat di gruppo"));
    auto* groupLayout = new QGridLayout(groupBox);
    m_groupName = new QLineEdit;
    m_groupName->setPlaceholderText(tr("Nome del nuovo gruppo"));
    auto* create = new QPushButton(tr("Crea gruppo"));
    m_group = new QComboBox;
    m_group->setMinimumWidth(220);
    m_group->setPlaceholderText(tr("Seleziona un gruppo"));
    m_groupMember = new QComboBox;
    m_groupMember->setMinimumWidth(180);
    auto* invite = new QPushButton(tr("Invita studente"));
    auto* leave = new QPushButton(tr("Esci dal gruppo"));
    auto* remove = new QPushButton(tr("Elimina gruppo"));
    m_groupMessage = new QLineEdit;
    m_groupMessage->setPlaceholderText(tr("Scrivi al gruppo selezionato..."));
    auto* sendGroup = new QPushButton(tr("Invia al gruppo"));
    groupLayout->addWidget(m_groupName, 0, 0, 1, 2);
    groupLayout->addWidget(create, 0, 2);
    groupLayout->addWidget(m_group, 1, 0, 1, 2);
    groupLayout->addWidget(m_groupMember, 2, 0, 1, 2);
    groupLayout->addWidget(invite, 2, 2);
    groupLayout->addWidget(m_groupMessage, 3, 0, 1, 2);
    groupLayout->addWidget(sendGroup, 3, 2);
    groupLayout->addWidget(leave, 4, 0);
    groupLayout->addWidget(remove, 4, 1);
    layout->addWidget(groupBox);

    connect(create, &QPushButton::clicked, this, [this] {
        if (m_groupName->text().trimmed().isEmpty()) {
            QMessageBox::information(this, tr("Nome mancante"), tr("Inserire il nome del gruppo."));
            return;
        }
        m_client.createGroup(m_groupName->text());
        m_groupName->clear();
    });
    connect(invite, &QPushButton::clicked, this, [this] {
        const QString groupId = m_group->currentData().toString();
        const QString memberId = m_groupMember->currentData().toString();
        if (groupId.isEmpty() || memberId.isEmpty()) {
            QMessageBox::information(this, tr("Dati mancanti"), tr("Selezionare un gruppo e uno studente online."));
            return;
        }
        m_client.inviteGroupMember(groupId, memberId);
    });
    connect(leave, &QPushButton::clicked, this, [this] {
        const QString id = m_group->currentData().toString();
        if (!id.isEmpty()) m_client.leaveGroup(id);
    });
    connect(remove, &QPushButton::clicked, this, [this] {
        const QString id = m_group->currentData().toString();
        if (!id.isEmpty() && QMessageBox::question(this, tr("Elimina gruppo"),
             tr("Eliminare definitivamente il gruppo selezionato?")) == QMessageBox::Yes)
            m_client.deleteGroup(id);
    });
    connect(sendGroup, &QPushButton::clicked, this, [this] {
        const QString id = m_group->currentData().toString();
        if (id.isEmpty() || m_groupMessage->text().trimmed().isEmpty()) {
            QMessageBox::information(this, tr("Dati mancanti"), tr("Selezionare un gruppo e scrivere un messaggio."));
            return;
        }
        m_client.sendGroupMessage(id, m_groupMessage->text());
        appendStatus(tr("[Io → gruppo %1] %2").arg(id.left(8), m_groupMessage->text()));
        m_groupMessage->clear();
    });
    connect(m_groupMessage, &QLineEdit::returnPressed, sendGroup, &QPushButton::click);

    m_transcript = new QPlainTextEdit;
    m_transcript->setReadOnly(true);
    layout->addWidget(m_transcript, 1);
    auto* disconnect = new QPushButton(tr("Disconnetti"));
    layout->addWidget(disconnect);
    connect(disconnect, &QPushButton::clicked, this, [this] {
        m_client.disconnectFromServer();
        m_pages->setCurrentIndex(0);
    });
    auto* tabs = new QTabWidget;
    tabs->addTab(page, tr("Chat"));
    return tabs;
}

QWidget* MainWindow::createAdminPanel()
{
    auto* page = new QWidget;
    auto* layout = new QVBoxLayout(page);
    auto* modeGroup = new QGroupBox(tr("Modalità di comunicazione tra studenti"));
    auto* modeLayout = new QHBoxLayout(modeGroup);
    m_mode = new QComboBox;
    m_mode->addItem(tr("Libera"), QStringLiteral("free"));
    m_mode->addItem(tr("Controllata (solo coppie autorizzate)"), QStringLiteral("controlled"));
    m_mode->addItem(tr("Bloccata"), QStringLiteral("blocked"));
    auto* setMode = new QPushButton(tr("Applica modalità"));
    modeLayout->addWidget(m_mode, 1);
    modeLayout->addWidget(setMode);
    layout->addWidget(modeGroup);
    connect(setMode, &QPushButton::clicked, this, &MainWindow::applyMode);

    auto* groupChat = new QGroupBox(tr("Chat di gruppo"));
    auto* groupLayout = new QHBoxLayout(groupChat);
    auto* groupsEnabled = new QCheckBox(tr("Consenti agli studenti di usare le chat di gruppo"));
    groupsEnabled->setChecked(true);
    groupLayout->addWidget(groupsEnabled);
    layout->addWidget(groupChat);
    connect(groupsEnabled, &QCheckBox::toggled, this, [this](bool enabled) {
        m_client.sendAdminCommand(QStringLiteral("admin_groups_set"),
                                  {{QStringLiteral("enabled"), enabled}});
    });

    auto* moderation = new QGroupBox(tr("Moderazione dei gruppi degli studenti"));
    auto* moderationLayout = new QGridLayout(moderation);
    m_adminGroup = new QComboBox;
    m_adminGroupMember = new QComboBox;
    auto* refreshGroups = new QPushButton(tr("Aggiorna elenco gruppi"));
    auto* removeMember = new QPushButton(tr("Rimuovi studente dal gruppo"));
    auto* deleteGroup = new QPushButton(tr("Elimina gruppo"));
    moderationLayout->addWidget(m_adminGroup,0,0,1,2);
    moderationLayout->addWidget(refreshGroups,0,2);
    moderationLayout->addWidget(m_adminGroupMember,1,0,1,2);
    moderationLayout->addWidget(removeMember,1,2);
    moderationLayout->addWidget(deleteGroup,2,0,1,3);
    layout->addWidget(moderation);
    connect(refreshGroups,&QPushButton::clicked,this,[this]{m_client.sendAdminCommand(QStringLiteral("admin_groups_list"));});
    connect(m_adminGroup,qOverload<int>(&QComboBox::currentIndexChanged),this,[this](int index){
        if(!m_adminGroupMember)return;
        m_adminGroupMember->clear();
        if(index<0)return;
        const QStringList members=m_adminGroup->itemData(index,Qt::UserRole+1).toStringList();
        for(const QString& id:members)m_adminGroupMember->addItem(id,id);
    });
    connect(removeMember,&QPushButton::clicked,this,[this]{
        const QString group=m_adminGroup->currentData().toString();
        const QString member=m_adminGroupMember->currentData().toString();
        if(group.isEmpty()||member.isEmpty()){QMessageBox::information(this,tr("Selezione mancante"),tr("Selezionare gruppo e studente."));return;}
        if(QMessageBox::question(this,tr("Rimuovi studente"),tr("Rimuovere %1 dal gruppo selezionato?").arg(member))==QMessageBox::Yes)
            m_client.sendAdminCommand(QStringLiteral("admin_group_member_remove"),{{QStringLiteral("group_id"),group},{QStringLiteral("member_id"),member}});
    });
    connect(deleteGroup,&QPushButton::clicked,this,[this]{
        const QString group=m_adminGroup->currentData().toString();
        if(group.isEmpty())return;
        if(QMessageBox::question(this,tr("Elimina gruppo"),tr("Eliminare il gruppo selezionato per tutti gli studenti?"))==QMessageBox::Yes)
            m_client.sendAdminCommand(QStringLiteral("admin_group_delete"),{{QStringLiteral("group_id"),group}});
    });
    auto* pairGroup = new QGroupBox(tr("Autorizzazione coppie di studenti"));
    auto* pairLayout = new QGridLayout(pairGroup);
    m_pairFirst = new QLineEdit;
    m_pairSecond = new QLineEdit;
    auto* allow = new QPushButton(tr("Autorizza coppia"));
    auto* revoke = new QPushButton(tr("Revoca autorizzazione"));
    auto* deny = new QPushButton(tr("Nega questa coppia"));
    pairLayout->addWidget(new QLabel(tr("Studente A:")),0,0);
    pairLayout->addWidget(m_pairFirst,0,1);
    pairLayout->addWidget(new QLabel(tr("Studente B:")),1,0);
    pairLayout->addWidget(m_pairSecond,1,1);
    pairLayout->addWidget(allow,2,0);
    pairLayout->addWidget(revoke,2,1);
    pairLayout->addWidget(deny,3,0,1,2);
    layout->addWidget(pairGroup);
    connect(allow, &QPushButton::clicked, this, [this] { authorizePair(true); });
    connect(revoke, &QPushButton::clicked, this, [this] { authorizePair(false); });
    connect(deny, &QPushButton::clicked, this, &MainWindow::denyPair);

    auto* blockGroup = new QGroupBox(tr("Blocco individuale"));
    auto* blockLayout = new QHBoxLayout(blockGroup);
    m_blockUser = new QLineEdit;
    m_blockUser->setPlaceholderText(tr("ID studente"));
    auto* block = new QPushButton(tr("Blocca"));
    auto* unblock = new QPushButton(tr("Sblocca"));
    blockLayout->addWidget(m_blockUser,1);
    blockLayout->addWidget(block);
    blockLayout->addWidget(unblock);
    layout->addWidget(blockGroup);
    connect(block, &QPushButton::clicked, this, [this] {
        m_client.sendAdminCommand(QStringLiteral("admin_user_block"), {{QStringLiteral("user_id"),m_blockUser->text().trimmed()}});
    });
    connect(unblock, &QPushButton::clicked, this, [this] {
        m_client.sendAdminCommand(QStringLiteral("admin_user_unblock"), {{QStringLiteral("user_id"),m_blockUser->text().trimmed()}});
    });
    layout->addStretch();
    return page;
}

void MainWindow::appendStatus(const QString& text)
{
    if (m_transcript) m_transcript->appendPlainText(text);
}

void MainWindow::login()
{
    m_client.login(m_username->text(), m_password->text());
}

void MainWindow::applyMode()
{
    m_client.sendAdminCommand(QStringLiteral("admin_policy_set"),
                              {{QStringLiteral("mode"),m_mode->currentData().toString()}});
}

void MainWindow::denyPair()
{
    const QString first = m_pairFirst->text().trimmed();
    const QString second = m_pairSecond->text().trimmed();
    if (first.isEmpty() || second.isEmpty() || first == second) {
        QMessageBox::warning(this, tr("Dati non validi"), tr("Inserire due ID diversi per negare la comunicazione."));
        return;
    }
    m_client.sendAdminCommand(QStringLiteral("admin_pair_deny"),
        {{QStringLiteral("first_user_id"), first},
         {QStringLiteral("second_user_id"), second}});
}

void MainWindow::authorizePair(bool allow)
{
    if (m_pairFirst->text().trimmed().isEmpty() || m_pairSecond->text().trimmed().isEmpty()) {
        QMessageBox::warning(this, tr("Dati mancanti"), tr("Inserire entrambi gli ID degli studenti."));
        return;
    }
    m_client.sendAdminCommand(allow ? QStringLiteral("admin_pair_allow") : QStringLiteral("admin_pair_revoke"),
        {{QStringLiteral("first_user_id"),m_pairFirst->text().trimmed()},
         {QStringLiteral("second_user_id"),m_pairSecond->text().trimmed()}});
}

void MainWindow::refreshRoster(const QStringList& onlineUsers)
{
    if (!m_recipient) return;
    const QString previous = m_recipient->currentData().toString();
    m_recipient->clear();
    for (const QString& id : onlineUsers) {
        if (id == m_client.userId()) continue;
        m_recipient->addItem(id, id);
    }
    const int index = m_recipient->findData(previous);
    if (index >= 0) m_recipient->setCurrentIndex(index);
    if (m_recipient->count() == 0)
        m_recipient->setToolTip(tr("Nessun altro utente online"));
    else
        m_recipient->setToolTip(tr("Seleziona un utente online"));
}

void MainWindow::addGroupToList(const QString& groupId)
{
    if (!m_group || groupId.trimmed().isEmpty() || m_group->findData(groupId) >= 0) return;
    m_group->addItem(tr("Gruppo %1").arg(groupId.left(8)), groupId);
    m_group->setCurrentIndex(m_group->count() - 1);
}
