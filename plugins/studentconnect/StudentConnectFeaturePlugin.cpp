// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <utility>

#include <QAbstractItemView>
#include <QCloseEvent>
#include <QDateTime>
#include <QHBoxLayout>
#include <QIcon>
#include <QInputDialog>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>
#include <QSignalBlocker>
#include <QSystemTrayIcon>
#include <QTextCursor>
#include <QVBoxLayout>

#include "ComputerControlInterface.h"
#include "FeatureWorkerManager.h"
#include "StudentConnectFeaturePlugin.h"
#include "VeyonMasterInterface.h"
#include "VeyonServerInterface.h"

namespace
{
class StudentConnectDialog final : public QDialog
{
public:
	using QDialog::QDialog;

protected:
	void closeEvent(QCloseEvent* event) override
	{
		hide();
		event->ignore();
	}

public:
	void reject() override
	{
		hide();
	}
};

QStringList setToStringList(const QSet<QString>& values)
{
	auto result = QStringList(values.cbegin(), values.cend());
	result.sort(Qt::CaseInsensitive);
	return result;
}
}

StudentConnectFeaturePlugin::StudentConnectFeaturePlugin(QObject* parent) :
	QObject(parent),
	m_studentConnectFeature(QStringLiteral("StudentConnect"),
							Feature::Flag::Action | Feature::Flag::AllComponents,
							Feature::Uid(QStringLiteral("e36f4a8f-28d3-4f2e-8e21-7d7a80e5be0c")),
							Feature::Uid(),
							tr("Student Connect"), {},
							tr("Allow teacher-controlled private and group messaging between students."),
							QStringLiteral(":/studentconnect/studentconnect.png")),
	m_features({m_studentConnectFeature})
{
	loadServicePolicy();
}

const FeatureList& StudentConnectFeaturePlugin::featureList() const
{
	return m_features;
}

QStringList StudentConnectFeaturePlugin::sensitiveArguments(Feature::Uid featureUid) const
{
	if (featureUid == m_studentConnectFeature.uid())
	{
		return sensitiveArgumentKeys({Argument::Text});
	}
	return {};
}

QString StudentConnectFeaturePlugin::canonicalName(const QString& name)
{
	return name.trimmed().toCaseFolded();
}

QString StudentConnectFeaturePlugin::pairKey(const QString& sender, const QString& recipient)
{
	return canonicalName(sender) + QChar(0x1f) + canonicalName(recipient);
}

QString StudentConnectFeaturePlugin::boundedMessage(const QString& text)
{
	return text.trimmed().left(MaximumMessageLength);
}

QStringList StudentConnectFeaturePlugin::sortedValues(const QSet<QString>& values)
{
	return setToStringList(values);
}

bool StudentConnectFeaturePlugin::validNameList(const QStringList& names)
{
	if (names.size() > MaximumStudents)
	{
		return false;
	}
	QSet<QString> unique;
	for (const auto& name : names)
	{
		const auto canonical = canonicalName(name);
		if (canonical.isEmpty() || canonical.size() > 255 || unique.contains(canonical))
		{
			return false;
		}
		unique.insert(canonical);
	}
	return true;
}

bool StudentConnectFeaturePlugin::controlFeature(Feature::Uid featureUid, Operation operation,
												 const QVariantMap& arguments,
												 const ComputerControlInterfaceList& computerControlInterfaces)
{
	Q_UNUSED(featureUid)
	Q_UNUSED(operation)
	Q_UNUSED(arguments)
	Q_UNUSED(computerControlInterfaces)

	// Every policy and message is bound to an individual authenticated computer connection.
	return false;
}

bool StudentConnectFeaturePlugin::startFeature(VeyonMasterInterface& master, const Feature& feature,
											   const ComputerControlInterfaceList& computerControlInterfaces)
{
	Q_UNUSED(computerControlInterfaces)

	if (feature.uid() != m_studentConnectFeature.uid())
	{
		return false;
	}
	loadMasterPolicy();
	showMasterDialog(master);
	return true;
}

void StudentConnectFeaturePlugin::loadMasterPolicy()
{
	if (m_masterPolicyLoaded)
	{
		return;
	}

	QSettings settings(QStringLiteral("Appfantasi"), QStringLiteral("VeyonPlus-StudentConnect"));
	m_masterGlobalEnabled = settings.value(QStringLiteral("studentConnect/master/globalEnabled"), false).toBool();
	m_masterPolicyVersion = settings.value(QStringLiteral("studentConnect/master/policyVersion"), 0).toLongLong();
	const auto enabled = settings.value(QStringLiteral("studentConnect/master/enabledStudents")).toStringList();
	const auto allowed = settings.value(QStringLiteral("studentConnect/master/allowedPairs")).toStringList();
	const auto individualAllowed = settings.value(QStringLiteral("studentConnect/master/individualAllowedPairs"));
	const auto savedGroupAllowed = settings.value(QStringLiteral("studentConnect/master/groupAllowedPairs")).toMap();
	const auto blocked = settings.value(QStringLiteral("studentConnect/master/blockedPairs")).toStringList();
	const auto groups = settings.value(QStringLiteral("studentConnect/master/groups")).toMap();

	m_enabledStudents = QSet<QString>(enabled.cbegin(), enabled.cend());
	m_allowedPairs = QSet<QString>(allowed.cbegin(), allowed.cend());
	// Migrate existing installations safely: permissions created before source
	// tracking existed are treated as individual grants and are never silently lost.
	const auto individualList = individualAllowed.isValid()
		? individualAllowed.toStringList() : allowed;
	m_individualAllowedPairs = QSet<QString>(individualList.cbegin(), individualList.cend());
	m_groupAllowedPairs.clear();
	for (auto it = savedGroupAllowed.cbegin(); it != savedGroupAllowed.cend(); ++it)
	{
		const auto values = it.value().toStringList();
		m_groupAllowedPairs.insert(it.key(), QSet<QString>(values.cbegin(), values.cend()));
	}
	m_blockedPairs = QSet<QString>(blocked.cbegin(), blocked.cend());
	m_groups.clear();
	for (auto it = groups.cbegin(); it != groups.cend(); ++it)
	{
		const auto members = it.value().toStringList();
		if (it.key().trimmed().isEmpty() == false && validNameList(members))
		{
			QStringList canonicalMembers;
			for (const auto& member : members)
			{
				canonicalMembers.append(canonicalName(member));
			}
			m_groups.insert(it.key(), canonicalMembers);
		}
	}
	rebuildAllowedPairsFromSources();
	m_masterPolicyLoaded = true;
}

void StudentConnectFeaturePlugin::rebuildAllowedPairsFromSources()
{
	m_allowedPairs = m_individualAllowedPairs;
	for (auto it = m_groupAllowedPairs.cbegin(); it != m_groupAllowedPairs.cend(); ++it)
	{
		m_allowedPairs.unite(it.value());
	}
}

bool StudentConnectFeaturePlugin::persistMasterPolicy()
{
	QVariantMap savedGroups;
	for (auto it = m_groups.cbegin(); it != m_groups.cend(); ++it)
	{
		savedGroups.insert(it.key(), it.value());
	}
	QVariantMap savedGroupAllowed;
	for (auto it = m_groupAllowedPairs.cbegin(); it != m_groupAllowedPairs.cend(); ++it)
	{
		savedGroupAllowed.insert(it.key(), sortedValues(it.value()));
	}

	QSettings settings(QStringLiteral("Appfantasi"), QStringLiteral("VeyonPlus-StudentConnect"));
	settings.setValue(QStringLiteral("studentConnect/master/globalEnabled"), m_masterGlobalEnabled);
	settings.setValue(QStringLiteral("studentConnect/master/policyVersion"), m_masterPolicyVersion);
	settings.setValue(QStringLiteral("studentConnect/master/enabledStudents"), sortedValues(m_enabledStudents));
	settings.setValue(QStringLiteral("studentConnect/master/allowedPairs"), sortedValues(m_allowedPairs));
	settings.setValue(QStringLiteral("studentConnect/master/individualAllowedPairs"), sortedValues(m_individualAllowedPairs));
	settings.setValue(QStringLiteral("studentConnect/master/groupAllowedPairs"), savedGroupAllowed);
	settings.setValue(QStringLiteral("studentConnect/master/blockedPairs"), sortedValues(m_blockedPairs));
	settings.setValue(QStringLiteral("studentConnect/master/groups"), savedGroups);
	settings.sync();
	return settings.status() == QSettings::NoError;
}

void StudentConnectFeaturePlugin::loadServicePolicy()
{
	QSettings settings(QStringLiteral("Appfantasi"), QStringLiteral("VeyonPlus-StudentConnect"));
	m_serviceEnabled = settings.value(QStringLiteral("studentConnect/service/enabled"), false).toBool();
	m_servicePolicyVersion = settings.value(QStringLiteral("studentConnect/service/policyVersion"), 0).toLongLong();

	const auto visiblePeers = settings.value(QStringLiteral("studentConnect/service/visiblePeers")).toStringList();
	const auto onlinePeers = settings.value(QStringLiteral("studentConnect/service/onlinePeers")).toStringList();
	const auto recipients = settings.value(QStringLiteral("studentConnect/service/allowedRecipients")).toStringList();
	const auto senders = settings.value(QStringLiteral("studentConnect/service/allowedSenders")).toStringList();
	m_serviceVisiblePeers.clear();
	m_serviceOnlinePeers.clear();
	m_serviceAllowedRecipients.clear();
	m_serviceAllowedSenders.clear();

	if (validNameList(visiblePeers))
	{
		for (const auto& name : visiblePeers)
		{
			m_serviceVisiblePeers.insert(canonicalName(name));
		}
	}
	else
	{
		m_serviceEnabled = false;
	}
	if (validNameList(onlinePeers))
	{
		for (const auto& name : onlinePeers)
		{
			m_serviceOnlinePeers.insert(canonicalName(name));
		}
	}
	else
	{
		m_serviceEnabled = false;
	}
	if (validNameList(recipients))
	{
		for (const auto& name : recipients)
		{
			m_serviceAllowedRecipients.insert(canonicalName(name));
		}
	}
	else
	{
		m_serviceEnabled = false;
	}
	if (validNameList(senders))
	{
		for (const auto& name : senders)
		{
			m_serviceAllowedSenders.insert(canonicalName(name));
		}
	}
	else
	{
		m_serviceEnabled = false;
	}
}

bool StudentConnectFeaturePlugin::persistServicePolicy()
{
	QSettings settings(QStringLiteral("Appfantasi"), QStringLiteral("VeyonPlus-StudentConnect"));
	settings.setValue(QStringLiteral("studentConnect/service/enabled"), m_serviceEnabled);
	settings.setValue(QStringLiteral("studentConnect/service/policyVersion"), m_servicePolicyVersion);
	settings.setValue(QStringLiteral("studentConnect/service/visiblePeers"), sortedValues(m_serviceVisiblePeers));
	settings.setValue(QStringLiteral("studentConnect/service/onlinePeers"), sortedValues(m_serviceOnlinePeers));
	settings.setValue(QStringLiteral("studentConnect/service/allowedRecipients"), sortedValues(m_serviceAllowedRecipients));
	settings.setValue(QStringLiteral("studentConnect/service/allowedSenders"), sortedValues(m_serviceAllowedSenders));
	settings.sync();
	return settings.status() == QSettings::NoError;
}

void StudentConnectFeaturePlugin::showMasterDialog(VeyonMasterInterface& master)
{
	if (m_masterDialog)
	{
		refreshMasterView();
		m_masterDialog->showNormal();
		m_masterDialog->raise();
		m_masterDialog->activateWindow();
		return;
	}

	m_masterComputerInterfaces = master.allComputerControlInterfaces();
	m_computersByName.clear();
	m_computerDisplayNames.clear();
	for (const auto& computer : std::as_const(m_masterComputerInterfaces))
	{
		if (!computer || computer.data() == &master.localSessionControlInterface())
		{
			continue;
		}
		const auto displayName = computer->computerName().trimmed();
		const auto key = canonicalName(displayName);
		if (key.isEmpty())
		{
			continue;
		}
		m_computersByName.insert(key, computer);
		m_computerDisplayNames.insert(key, displayName);

		if (m_observedComputerInterfaces.contains(computer.data()) == false)
		{
			m_observedComputerInterfaces.insert(computer.data());
			connect(computer.data(), &ComputerControlInterface::stateChanged, this,
					[this, computer]() {
						refreshMasterView();
						if (m_masterGlobalEnabled)
						{
							syncAllPolicies();
						}
						else if (computer && computer->state() == ComputerControlInterface::State::Connected)
						{
							syncPolicyToComputer(computer);
						}
					});
		}
	}

	auto dialog = new StudentConnectDialog(master.mainWindow());
	dialog->setWindowTitle(tr("Veyon Plus - Student Connect"));
	dialog->setMinimumSize(680, 520);
	dialog->setWindowFlags(Qt::Window | Qt::WindowTitleHint | Qt::WindowSystemMenuHint |
						   Qt::WindowMinMaxButtonsHint | Qt::WindowCloseButtonHint);

	auto layout = new QVBoxLayout(dialog);
	auto title = new QLabel(tr("Student Connect"), dialog);
	auto titleFont = title->font();
	titleFont.setBold(true);
	titleFont.setPointSize(titleFont.pointSize() + 2);
	title->setFont(titleFont);
	title->setAlignment(Qt::AlignCenter);
	layout->addWidget(title);

	layout->addWidget(new QLabel(
		tr("Abilita gli studenti singolarmente e autorizza le comunicazioni tra coppie o gruppi. "
		   "Per impostazione iniziale tutte le autorizzazioni sono negate."), dialog));

	auto* globalLayout = new QHBoxLayout;
	m_globalStatus = new QLabel(dialog);
	auto* enableAllButton = new QPushButton(tr("Abilita Student Connect per tutti"), dialog);
	auto* disableAllButton = new QPushButton(tr("Disabilita Student Connect per tutti"), dialog);
	globalLayout->addWidget(m_globalStatus, 1);
	globalLayout->addWidget(enableAllButton);
	globalLayout->addWidget(disableAllButton);
	layout->addLayout(globalLayout);

	m_masterRoster = new QListWidget(dialog);
	m_masterRoster->setSelectionMode(QAbstractItemView::ExtendedSelection);
	m_masterRoster->setMinimumHeight(150);
	layout->addWidget(m_masterRoster);

	auto pairLayout = new QHBoxLayout;
	m_senderSelector = new QComboBox(dialog);
	m_recipientSelector = new QComboBox(dialog);
	m_senderSelector->setMinimumWidth(140);
	m_recipientSelector->setMinimumWidth(140);
	pairLayout->addWidget(new QLabel(tr("Mittente:"), dialog));
	pairLayout->addWidget(m_senderSelector, 1);
	pairLayout->addWidget(new QLabel(tr("Destinatario:"), dialog));
	pairLayout->addWidget(m_recipientSelector, 1);
	layout->addLayout(pairLayout);

	auto pairButtons = new QHBoxLayout;
	auto allowPairButton = new QPushButton(tr("Autorizza coppia"), dialog);
	auto blockPairButton = new QPushButton(tr("Blocca direzione"), dialog);
	auto revokePairButton = new QPushButton(tr("Revoca autorizzazione"), dialog);
	pairButtons->addWidget(allowPairButton);
	pairButtons->addWidget(blockPairButton);
	pairButtons->addWidget(revokePairButton);
	layout->addLayout(pairButtons);

	auto groupLayout = new QHBoxLayout;
	m_groupSelector = new QComboBox(dialog);
	auto saveGroupButton = new QPushButton(tr("Salva gruppo dalla selezione"), dialog);
	auto applyGroupButton = new QPushButton(tr("Autorizza comunicazione nel gruppo"), dialog);
	auto deleteGroupButton = new QPushButton(tr("Elimina gruppo"), dialog);
	groupLayout->addWidget(m_groupSelector, 1);
	groupLayout->addWidget(saveGroupButton);
	groupLayout->addWidget(applyGroupButton);
	groupLayout->addWidget(deleteGroupButton);
	layout->addLayout(groupLayout);

	m_masterStatus = new QLabel(tr("Le autorizzazioni non sono ancora state concesse."), dialog);
	m_masterStatus->setWordWrap(true);
	layout->addWidget(m_masterStatus);

	m_masterTranscript = new QTextEdit(dialog);
	m_masterTranscript->setReadOnly(true);
	m_masterTranscript->setMaximumHeight(120);
	m_masterTranscript->setPlaceholderText(tr("Qui compariranno gli eventi di Student Connect."));
	QSettings teacherMessageSettings(QStringLiteral("Appfantasi"), QStringLiteral("VeyonPlus-StudentConnect"));
	const auto savedTeacherMessages =
		teacherMessageSettings.value(QStringLiteral("studentConnect/master/teacherMessages")).toStringList();
	for (const auto& savedMessage : savedTeacherMessages)
	{
		m_masterTranscript->append(savedMessage);
	}
	layout->addWidget(m_masterTranscript);

	auto teacherMessageLayout = new QHBoxLayout;
	m_masterTeacherMessageInput = new QLineEdit(dialog);
	m_masterTeacherMessageInput->setMaxLength(MaximumMessageLength);
	m_masterTeacherMessageInput->setPlaceholderText(tr("Scrivi un messaggio agli studenti selezionati..."));
	m_masterTeacherMessageButton = new QPushButton(tr("Invia come docente"), dialog);
	teacherMessageLayout->addWidget(m_masterTeacherMessageInput, 1);
	teacherMessageLayout->addWidget(m_masterTeacherMessageButton);
	layout->addLayout(teacherMessageLayout);

	m_masterDialog = dialog;

	connect(m_masterRoster, &QListWidget::itemChanged, this, [this](QListWidgetItem* item) {
		if (item == nullptr) return;
		const auto name = canonicalName(item->data(Qt::UserRole).toString());
		if (name.isEmpty()) return;
		const auto previousEnabled = m_enabledStudents;
		const auto previousIndividual = m_individualAllowedPairs;
		const auto previousAllowed = m_allowedPairs;
		if (item->checkState() == Qt::Checked)
		{
			m_enabledStudents.insert(name);
			for (const auto& peer : m_enabledStudents)
			{
				if (peer == name) continue;
				const auto outgoing = pairKey(name, peer);
				const auto incoming = pairKey(peer, name);
				if (!m_blockedPairs.contains(outgoing)) m_individualAllowedPairs.insert(outgoing);
				if (!m_blockedPairs.contains(incoming)) m_individualAllowedPairs.insert(incoming);
			}
		}
		else
		{
			m_enabledStudents.remove(name);
		}
		rebuildAllowedPairsFromSources();
		if (!persistMasterPolicy())
		{
			m_enabledStudents = previousEnabled;
			m_individualAllowedPairs = previousIndividual;
			m_allowedPairs = previousAllowed;
			setStatus(tr("Errore: impossibile salvare le abilitazioni."));
			refreshMasterView();
			return;
		}
		setStatus(tr("Abilitazioni aggiornate. Comunicazione bidirezionale attiva tra gli studenti abilitati; i blocchi espliciti restano validi."));
		syncAllPolicies();
		refreshMasterView();
	});

	connect(enableAllButton, &QPushButton::clicked, this, [this]() { setGlobalEnabled(true); });
	connect(disableAllButton, &QPushButton::clicked, this, [this]() { setGlobalEnabled(false); });
	connect(allowPairButton, &QPushButton::clicked, this, [this]() { updatePairPermission(true, false); });
	connect(blockPairButton, &QPushButton::clicked, this, [this]() { updatePairPermission(false, true); });
	connect(revokePairButton, &QPushButton::clicked, this, [this]() { updatePairPermission(false, false); });
	connect(saveGroupButton, &QPushButton::clicked, this, &StudentConnectFeaturePlugin::saveSelectedGroup);
	connect(applyGroupButton, &QPushButton::clicked, this, &StudentConnectFeaturePlugin::applySelectedGroup);
	connect(deleteGroupButton, &QPushButton::clicked, this, &StudentConnectFeaturePlugin::deleteSelectedGroup);
	connect(m_masterTeacherMessageButton, &QPushButton::clicked, this, &StudentConnectFeaturePlugin::sendTeacherMessage);
	connect(m_masterTeacherMessageInput, &QLineEdit::returnPressed, this, &StudentConnectFeaturePlugin::sendTeacherMessage);

	refreshMasterView();
	syncAllPolicies();
	dialog->show();
}

void StudentConnectFeaturePlugin::sendTeacherMessage()
{
	if (!m_masterTeacherMessageInput || !m_masterRoster || !m_masterGlobalEnabled)
	{
		setStatus(tr("Abilita Student Connect prima di inviare messaggi."));
		return;
	}
	const auto text = boundedMessage(m_masterTeacherMessageInput->text());
	if (text.isEmpty()) return;

	QStringList recipients;
	for (const auto* item : m_masterRoster->selectedItems())
	{
		const auto name = canonicalName(item->data(Qt::UserRole).toString());
		if (m_enabledStudents.contains(name) && !recipients.contains(name)) recipients.append(name);
	}
	if (recipients.isEmpty())
	{
		setStatus(tr("Seleziona uno o più studenti nel registro per inviare il messaggio."));
		return;
	}

	int delivered = 0;
	for (const auto& recipient : recipients)
	{
		const auto target = m_computersByName.value(recipient);
		if (!target || target->state() != ComputerControlInterface::State::Connected) continue;
		target->sendFeatureMessage(
			FeatureMessage{m_studentConnectFeature.uid(), Command::DeliverMessage}
				.addArgument(Argument::Sender, QStringLiteral("__veyon_teacher__"))
				.addArgument(Argument::Text, text)
				.addArgument(Argument::MessageId, QUuid::createUuid()));
		++delivered;
	}
	if (m_masterTranscript)
	{
		m_masterTranscript->append(tr("Docente → %1 studenti: %2").arg(delivered).arg(text.toHtmlEscaped()));
	}
	m_masterTeacherMessageInput->clear();
	setStatus(tr("Messaggio del docente inviato a %1 studenti collegati.").arg(delivered));
}

void StudentConnectFeaturePlugin::refreshMasterView()
{
	if (!m_masterDialog || !m_masterRoster)
	{
		return;
	}

	if (m_globalStatus)
	{
		m_globalStatus->setText(m_masterGlobalEnabled
								? tr("Stato generale: ABILITATO")
								: tr("Stato generale: DISABILITATO"));
	}
	const QSignalBlocker blocker(m_masterRoster);
	m_masterRoster->clear();
	QStringList names = m_computerDisplayNames.values();
	names.sort(Qt::CaseInsensitive);
	for (const auto& displayName : names)
	{
		const auto key = canonicalName(displayName);
		auto* item = new QListWidgetItem(displayName, m_masterRoster);
		item->setData(Qt::UserRole, key);
		item->setFlags(item->flags() | Qt::ItemIsUserCheckable | Qt::ItemIsSelectable | Qt::ItemIsEnabled);
		item->setCheckState(m_enabledStudents.contains(key) ? Qt::Checked : Qt::Unchecked);
		const auto computer = m_computersByName.value(key);
		item->setToolTip(computer && computer->state() == ComputerControlInterface::State::Connected
							 ? tr("Connesso") : tr("Non connesso"));
	}

	if (m_senderSelector && m_recipientSelector)
	{
		const auto previousSender = m_senderSelector->currentData().toString();
		const auto previousRecipient = m_recipientSelector->currentData().toString();
		const QSignalBlocker senderBlocker(m_senderSelector);
		const QSignalBlocker recipientBlocker(m_recipientSelector);
		m_senderSelector->clear();
		m_recipientSelector->clear();
		for (auto it = m_computerDisplayNames.cbegin(); it != m_computerDisplayNames.cend(); ++it)
		{
			m_senderSelector->addItem(it.value(), it.key());
			m_recipientSelector->addItem(it.value(), it.key());
		}
		const auto senderIndex = m_senderSelector->findData(previousSender);
		const auto recipientIndex = m_recipientSelector->findData(previousRecipient);
		if (senderIndex >= 0) m_senderSelector->setCurrentIndex(senderIndex);
		if (recipientIndex >= 0) m_recipientSelector->setCurrentIndex(recipientIndex);
	}
	refreshGroupSelector();
}

void StudentConnectFeaturePlugin::refreshGroupSelector()
{
	if (!m_groupSelector)
	{
		return;
	}
	const auto previous = m_groupSelector->currentText();
	const QSignalBlocker blocker(m_groupSelector);
	m_groupSelector->clear();
	for (auto it = m_groups.cbegin(); it != m_groups.cend(); ++it)
	{
		m_groupSelector->addItem(it.key());
	}
	const auto index = m_groupSelector->findText(previous);
	if (index >= 0)
	{
		m_groupSelector->setCurrentIndex(index);
	}
}

QStringList StudentConnectFeaturePlugin::visiblePeersFor(const QString& student) const
{
	QStringList result;
	for (const auto& peer : m_enabledStudents)
	{
		if (peer != student)
		{
			result.append(m_computerDisplayNames.value(peer, peer));
		}
	}
	// The teacher is a virtual endpoint on the authenticated Veyon Master
	// connection, not a regular student computer in the Veyon roster.
	result.append(QStringLiteral("__veyon_teacher__"));
	result.sort(Qt::CaseInsensitive);
	return result;
}

QStringList StudentConnectFeaturePlugin::onlinePeersFor(const QString& student) const
{
	QStringList result;
	for (auto it = m_computersByName.cbegin(); it != m_computersByName.cend(); ++it)
	{
		if (it.key() != student && m_enabledStudents.contains(it.key()) && it.value() &&
			it.value()->state() == ComputerControlInterface::State::Connected)
		{
			result.append(m_computerDisplayNames.value(it.key(), it.key()));
		}
	}
	result.append(QStringLiteral("__veyon_teacher__"));
	result.sort(Qt::CaseInsensitive);
	return result;
}

QStringList StudentConnectFeaturePlugin::allowedRecipientsFor(const QString& student) const
{
	QStringList result;
	for (const auto& recipient : m_enabledStudents)
	{
		const auto key = pairKey(student, recipient);
		if (student != recipient && m_allowedPairs.contains(key) && m_blockedPairs.contains(key) == false)
		{
			result.append(m_computerDisplayNames.value(recipient, recipient));
		}
	}
	// Every enabled student can contact the teacher; peer-to-peer contacts
	// remain individually controlled by the directed pair permissions.
	result.append(QStringLiteral("__veyon_teacher__"));
	result.sort(Qt::CaseInsensitive);
	return result;
}

QStringList StudentConnectFeaturePlugin::allowedSendersFor(const QString& student) const
{
	QStringList result;
	for (const auto& sender : m_enabledStudents)
	{
		const auto key = pairKey(sender, student);
		if (sender != student && m_allowedPairs.contains(key) && m_blockedPairs.contains(key) == false)
		{
			result.append(m_computerDisplayNames.value(sender, sender));
		}
	}
	// Allow the teacher endpoint as a sender as well, so the same policy
	// can support teacher-to-student messages on this authenticated channel.
	result.append(QStringLiteral("__veyon_teacher__"));
	result.sort(Qt::CaseInsensitive);
	return result;
}

void StudentConnectFeaturePlugin::syncPolicyToComputer(const ComputerControlInterface::Pointer& computer)
{
	if (!computer || computer->state() != ComputerControlInterface::State::Connected)
	{
		return;
	}
	const auto key = canonicalName(computer->computerName());
	if (key.isEmpty())
	{
		return;
	}
	const bool enabled = m_masterGlobalEnabled && m_enabledStudents.contains(key);
	computer->sendFeatureMessage(
		FeatureMessage{m_studentConnectFeature.uid(), Command::ApplyPolicy}
			.addArgument(Argument::Enabled, enabled)
			.addArgument(Argument::VisiblePeers, enabled ? visiblePeersFor(key) : QStringList{})
			.addArgument(Argument::OnlinePeers, enabled ? onlinePeersFor(key) : QStringList{})
			.addArgument(Argument::AllowedRecipients, enabled ? allowedRecipientsFor(key) : QStringList{})
			.addArgument(Argument::AllowedSenders, enabled ? allowedSendersFor(key) : QStringList{})
			.addArgument(Argument::PolicyVersion, m_masterPolicyVersion));
}

void StudentConnectFeaturePlugin::syncAllPolicies()
{
	++m_masterPolicyVersion;
	if (m_masterPolicyVersion <= 0) m_masterPolicyVersion = 1;
	QSettings settings(QStringLiteral("Appfantasi"), QStringLiteral("VeyonPlus-StudentConnect"));
	settings.setValue(QStringLiteral("studentConnect/master/policyVersion"), m_masterPolicyVersion);
	settings.sync();
	m_policyAcknowledgements.clear();
	int connected = 0;
	for (auto it = m_computersByName.cbegin(); it != m_computersByName.cend(); ++it)
	{
		if (it.value() && it.value()->state() == ComputerControlInterface::State::Connected)
		{
			++connected;
		}
		syncPolicyToComputer(it.value());
	}
	setStatus(tr("Policy %1 inviata. In attesa di conferma da %2 PC collegati; i PC offline riceveranno la policy alla riconnessione.")
		.arg(m_masterPolicyVersion).arg(connected));
}

void StudentConnectFeaturePlugin::setGlobalEnabled(bool enabled)
{
	if (m_masterGlobalEnabled == enabled)
	{
		setStatus(enabled ? tr("Student Connect è già abilitato globalmente.")
						  : tr("Student Connect è già disabilitato globalmente."));
		return;
	}

	const bool previousGlobalState = m_masterGlobalEnabled;
	const auto previousEnabledStudents = m_enabledStudents;
	const auto previousIndividualAllowedPairs = m_individualAllowedPairs;
	const auto previousAllowedPairs = m_allowedPairs;
	m_masterGlobalEnabled = enabled;
	if (enabled)
	{
		for (auto it = m_computerDisplayNames.cbegin(); it != m_computerDisplayNames.cend(); ++it)
		{
			m_enabledStudents.insert(it.key());
		}
		for (const auto& sender : m_enabledStudents)
		{
			for (const auto& recipient : m_enabledStudents)
			{
				if (sender == recipient) continue;
				const auto key = pairKey(sender, recipient);
				if (!m_blockedPairs.contains(key)) m_individualAllowedPairs.insert(key);
			}
		}
	}
	rebuildAllowedPairsFromSources();

	if (!persistMasterPolicy())
	{
		m_masterGlobalEnabled = previousGlobalState;
		m_enabledStudents = previousEnabledStudents;
		m_individualAllowedPairs = previousIndividualAllowedPairs;
		m_allowedPairs = previousAllowedPairs;
		setStatus(tr("Errore: impossibile salvare lo stato generale di Student Connect."));
		refreshMasterView();
		return;
	}

	syncAllPolicies();
	refreshMasterView();
	setStatus(enabled
			  ? tr("Student Connect abilitato per tutti. Le chat bidirezionali sono attive tra gli studenti abilitati; puoi bloccare singole direzioni.")
			  : tr("Student Connect disabilitato per tutti. Le autorizzazioni individuali sono state conservate."));
}

void StudentConnectFeaturePlugin::setStatus(const QString& status)
{
	if (m_masterStatus)
	{
		m_masterStatus->setText(status);
	}
}

void StudentConnectFeaturePlugin::saveSelectedGroup()
{
	if (!m_masterRoster)
	{
		return;
	}
	QStringList members;
	for (const auto* item : m_masterRoster->selectedItems())
	{
		if (item)
		{
			members.append(canonicalName(item->data(Qt::UserRole).toString()));
		}
	}
	members.removeDuplicates();
	if (members.size() < 2)
	{
		setStatus(tr("Seleziona almeno due PC nel registro per creare un gruppo."));
		return;
	}
	bool accepted = false;
	const auto name = QInputDialog::getText(m_masterDialog, tr("Nuovo gruppo"),
											tr("Nome del gruppo:"), QLineEdit::Normal, {}, &accepted).trimmed();
	if (!accepted || name.isEmpty())
	{
		return;
	}
	const auto previous = m_groups;
	const auto previousAllowed = m_allowedPairs;
	const auto previousGroupAllowed = m_groupAllowedPairs;
	const bool replacingAuthorizedGroup = m_groupAllowedPairs.contains(name);
	m_groups.insert(name, members);
	if (replacingAuthorizedGroup)
	{
		// Changing membership invalidates the old group-derived grant set
		// immediately. The teacher must explicitly authorize the new roster.
		m_groupAllowedPairs.remove(name);
		rebuildAllowedPairsFromSources();
	}
	if (!persistMasterPolicy())
	{
		m_groups = previous;
		m_allowedPairs = previousAllowed;
		m_groupAllowedPairs = previousGroupAllowed;
		setStatus(tr("Errore: impossibile salvare il gruppo."));
		return;
	}
	if (replacingAuthorizedGroup)
	{
		syncAllPolicies();
	}
	refreshGroupSelector();
	if (m_groupSelector)
	{
		m_groupSelector->setCurrentText(name);
	}
	setStatus(tr("Gruppo salvato. Per consentire i messaggi tra i membri, seleziona «Autorizza comunicazione nel gruppo»."));
}

void StudentConnectFeaturePlugin::applySelectedGroup()
{
	if (!m_groupSelector || m_groupSelector->currentText().isEmpty() || m_groups.isEmpty())
	{
		setStatus(tr("Seleziona prima un gruppo."));
		return;
	}

	const auto groupName = m_groupSelector->currentText();
	const auto previousAllowed = m_allowedPairs;
	const auto previousIndividual = m_individualAllowedPairs;
	const auto previousGroupAllowed = m_groupAllowedPairs;
	const auto previousBlocked = m_blockedPairs;
	const auto previousEnabled = m_enabledStudents;
	const auto members = m_groups.value(groupName);

	// Applying a group grants every directed pair in both directions. Store
	// these grants under the group identity so later edits/deletion can revoke
	// only permissions originating from this group.
	QSet<QString> activeMembers;
	for (const auto& member : members)
	{
		if (m_computerDisplayNames.contains(member))
		{
			activeMembers.insert(member);
			m_enabledStudents.insert(member);
		}
	}
	if (activeMembers.size() < 2)
	{
		m_enabledStudents = previousEnabled;
		setStatus(tr("Il gruppo deve contenere almeno due PC presenti nel registro docente."));
		return;
	}

	QSet<QString> groupGrants;
	int grantedDirections = 0;
	const auto orderedMembers = sortedValues(activeMembers);
	for (int first = 0; first < orderedMembers.size(); ++first)
	{
		for (int second = first + 1; second < orderedMembers.size(); ++second)
		{
			const auto& left = orderedMembers.at(first);
			const auto& right = orderedMembers.at(second);
			const auto leftToRight = pairKey(left, right);
			const auto rightToLeft = pairKey(right, left);
			groupGrants.insert(leftToRight);
			groupGrants.insert(rightToLeft);
			m_blockedPairs.remove(leftToRight);
			m_blockedPairs.remove(rightToLeft);
			if (!m_allowedPairs.contains(leftToRight)) ++grantedDirections;
			if (!m_allowedPairs.contains(rightToLeft)) ++grantedDirections;
		}
	}
	m_groupAllowedPairs.insert(groupName, groupGrants);
	rebuildAllowedPairsFromSources();

	if (!persistMasterPolicy())
	{
		m_allowedPairs = previousAllowed;
		m_individualAllowedPairs = previousIndividual;
		m_groupAllowedPairs = previousGroupAllowed;
		m_blockedPairs = previousBlocked;
		m_enabledStudents = previousEnabled;
		setStatus(tr("Errore: impossibile salvare le abilitazioni e le autorizzazioni del gruppo."));
		refreshMasterView();
		return;
	}

	syncAllPolicies();
	refreshMasterView();
	if (m_masterGlobalEnabled)
	{
		setStatus(tr("Gruppo autorizzato in entrambe le direzioni. Membri abilitati: %1; direzioni autorizzate: %2.")
					  .arg(activeMembers.size()).arg(grantedDirections));
	}
	else
	{
		setStatus(tr("Gruppo autorizzato in entrambe le direzioni e membri abilitati. Per attivare la chat, abilita Student Connect globalmente."));
	}
}

void StudentConnectFeaturePlugin::deleteSelectedGroup()
{
	if (!m_groupSelector || m_groupSelector->currentText().isEmpty())
	{
		return;
	}
	const auto groupName = m_groupSelector->currentText();
	const auto previousGroups = m_groups;
	const auto previousAllowed = m_allowedPairs;
	const auto previousGroupAllowed = m_groupAllowedPairs;
	m_groups.remove(groupName);
	m_groupAllowedPairs.remove(groupName);
	rebuildAllowedPairsFromSources();
	if (!persistMasterPolicy())
	{
		m_groups = previousGroups;
		m_allowedPairs = previousAllowed;
		m_groupAllowedPairs = previousGroupAllowed;
		setStatus(tr("Errore: impossibile eliminare il gruppo."));
		return;
	}
	syncAllPolicies();
	refreshGroupSelector();
	setStatus(tr("Gruppo eliminato. Revocate solo le autorizzazioni generate da questo gruppo; restano quelle individuali e degli altri gruppi."));
}

void StudentConnectFeaturePlugin::updatePairPermission(bool allow, bool block)
{
	if (!m_senderSelector || !m_recipientSelector)
	{
		return;
	}
	const auto sender = m_senderSelector->currentData().toString();
	const auto recipient = m_recipientSelector->currentData().toString();
	if (sender.isEmpty() || recipient.isEmpty() || sender == recipient)
	{
		setStatus(tr("Seleziona due studenti diversi."));
		return;
	}
	if (m_enabledStudents.contains(sender) == false || m_enabledStudents.contains(recipient) == false)
	{
		setStatus(tr("Abilita entrambi gli studenti prima di autorizzare la comunicazione."));
		return;
	}

	const auto previousAllowed = m_allowedPairs;
	const auto previousIndividual = m_individualAllowedPairs;
	const auto previousGroupAllowed = m_groupAllowedPairs;
	const auto previousBlocked = m_blockedPairs;
	const auto key = pairKey(sender, recipient);
	if (allow)
	{
		m_blockedPairs.remove(key);
		m_individualAllowedPairs.insert(key);
		setStatus(tr("Comunicazione autorizzata da %1 a %2.").arg(m_computerDisplayNames.value(sender), m_computerDisplayNames.value(recipient)));
	}
	else if (block)
	{
		m_individualAllowedPairs.remove(key);
		m_blockedPairs.insert(key);
		setStatus(tr("Comunicazione bloccata da %1 a %2.").arg(m_computerDisplayNames.value(sender), m_computerDisplayNames.value(recipient)));
	}
	else
	{
		m_individualAllowedPairs.remove(key);
		for (auto it = m_groupAllowedPairs.begin(); it != m_groupAllowedPairs.end(); ++it)
		{
			it.value().remove(key);
		}
		m_blockedPairs.remove(key);
		setStatus(tr("Autorizzazione revocata per la direzione selezionata."));
	}
	rebuildAllowedPairsFromSources();

	if (!persistMasterPolicy())
	{
		m_allowedPairs = previousAllowed;
		m_individualAllowedPairs = previousIndividual;
		m_groupAllowedPairs = previousGroupAllowed;
		m_blockedPairs = previousBlocked;
		setStatus(tr("Errore: impossibile salvare la modifica alle autorizzazioni."));
		return;
	}
	syncAllPolicies();
	refreshMasterView();
}

void StudentConnectFeaturePlugin::handleStudentMessage(ComputerControlInterface::Pointer source,
													   const FeatureMessage& message)
{
	if (!m_masterGlobalEnabled || !source || source->state() != ComputerControlInterface::State::Connected)
	{
		return;
	}
	const auto sender = canonicalName(source->computerName());
	if (!m_enabledStudents.contains(sender))
	{
		return;
	}

	const auto recipients = message.argument(Argument::Recipients).toStringList();
	const auto text = boundedMessage(message.argument(Argument::Text).toString());
	const auto messageId = message.argument(Argument::MessageId).toUuid();
	if (text.isEmpty() || messageId.isNull() || recipients.isEmpty() ||
		recipients.size() > MaximumRecipientsPerMessage || validNameList(recipients) == false)
	{
		return;
	}

	int delivered = 0;
	for (const auto& recipientName : recipients)
	{
		const auto recipient = canonicalName(recipientName);
		if (recipient == QStringLiteral("__veyon_teacher__"))
		{
			const auto teacherLine = QStringLiteral("[%1] %2 → Docente: %3")
				.arg(QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss")),
					 source->computerName().toHtmlEscaped(), text.toHtmlEscaped());
			QSettings settings(QStringLiteral("Appfantasi"), QStringLiteral("VeyonPlus-StudentConnect"));
			auto teacherMessages = settings.value(QStringLiteral("studentConnect/master/teacherMessages")).toStringList();
			teacherMessages.append(teacherLine);
			while (teacherMessages.size() > 300)
			{
				teacherMessages.removeFirst();
			}
			settings.setValue(QStringLiteral("studentConnect/master/teacherMessages"), teacherMessages);
			settings.sync();
			if (m_masterTranscript)
			{
				m_masterTranscript->append(teacherLine);
			}
			++delivered;
			continue;
		}

		const auto key = pairKey(sender, recipient);
		if (recipient == sender || m_enabledStudents.contains(recipient) == false ||
			m_allowedPairs.contains(key) == false || m_blockedPairs.contains(key) ||
			m_computersByName.contains(recipient) == false)
		{
			continue;
		}

		const auto target = m_computersByName.value(recipient);
		if (!target || target->state() != ComputerControlInterface::State::Connected)
		{
			continue;
		}
		target->sendFeatureMessage(
			FeatureMessage{m_studentConnectFeature.uid(), Command::DeliverMessage}
				.addArgument(Argument::Sender, source->computerName())
				.addArgument(Argument::Text, text)
				.addArgument(Argument::MessageId, messageId));
		++delivered;
	}

	if (m_masterTranscript)
	{
		m_masterTranscript->append(tr("%1 → %2 destinatari: %3")
									   .arg(source->computerName().toHtmlEscaped())
									   .arg(delivered)
									   .arg(text.toHtmlEscaped()));
	}
	if (m_masterStatus)
	{
		setStatus(tr("Messaggio da %1 instradato a %2 destinatari autorizzati.")
					  .arg(source->computerName().toHtmlEscaped()).arg(delivered));
	}
}

bool StudentConnectFeaturePlugin::handleFeatureMessage(ComputerControlInterface::Pointer computerControlInterface,
													   const FeatureMessage& message)
{
	if (message.featureUid() != m_studentConnectFeature.uid())
	{
		return false;
	}
	if (message.command<Command>() == Command::PolicyApplied)
	{
		const auto version = message.argument(Argument::PolicyVersion).toLongLong();
		const auto computerName = canonicalName(computerControlInterface->computerName());
		if (version == m_masterPolicyVersion && !computerName.isEmpty())
		{
			m_policyAcknowledgements.insert(computerName, version);
			int acknowledged = 0;
			int connected = 0;
			for (auto it = m_computersByName.cbegin(); it != m_computersByName.cend(); ++it)
			{
				if (it.value() && it.value()->state() == ComputerControlInterface::State::Connected)
				{
					++connected;
				}
			}
			for (auto it = m_policyAcknowledgements.cbegin(); it != m_policyAcknowledgements.cend(); ++it)
			{
				if (it.value() == m_masterPolicyVersion) ++acknowledged;
			}
			if (m_masterTranscript)
			{
				m_masterTranscript->append(tr("Policy Student Connect %1 applicata su %2 (%3/%4 PC collegati).")
					.arg(version).arg(computerControlInterface->computerName()).arg(acknowledged).arg(connected));
			}
			setStatus(tr("Sincronizzazione policy %1: conferme ricevute da %2/%3 PC collegati.")
				.arg(version).arg(acknowledged).arg(connected));
		}
	}
	else if (message.command<Command>() == Command::StudentMessage)
	{
		handleStudentMessage(computerControlInterface, message);
	}
	return true;
}

bool StudentConnectFeaturePlugin::handleFeatureMessage(VeyonServerInterface& server,
													   const MessageContext& messageContext,
													   const FeatureMessage& message)
{
	if (message.featureUid() != m_studentConnectFeature.uid())
	{
		return false;
	}
	if (server.isMessageContextAuthorized(messageContext) == false)
	{
		return true;
	}

	const auto command = message.command<Command>();
	if (command == Command::ApplyPolicy)
	{
		const auto visiblePeers = message.argument(Argument::VisiblePeers).toStringList();
		const auto onlinePeers = message.argument(Argument::OnlinePeers).toStringList();
		const auto recipients = message.argument(Argument::AllowedRecipients).toStringList();
		const auto senders = message.argument(Argument::AllowedSenders).toStringList();
		const auto policyVersion = message.argument(Argument::PolicyVersion).toLongLong();
		if (!message.hasArgument(Argument::Enabled) || !message.hasArgument(Argument::PolicyVersion) || policyVersion <= 0 ||
			validNameList(visiblePeers) == false || validNameList(onlinePeers) == false ||
			validNameList(recipients) == false || validNameList(senders) == false)
		{
			return true;
		}

		const auto previousEnabled = m_serviceEnabled;
		const auto previousVisiblePeers = m_serviceVisiblePeers;
		const auto previousOnlinePeers = m_serviceOnlinePeers;
		const auto previousRecipients = m_serviceAllowedRecipients;
		const auto previousSenders = m_serviceAllowedSenders;
		const auto previousPolicyVersion = m_servicePolicyVersion;

		m_serviceEnabled = message.argument(Argument::Enabled).toBool();
		m_serviceVisiblePeers.clear();
		m_serviceOnlinePeers.clear();
		for (const auto& name : visiblePeers) m_serviceVisiblePeers.insert(canonicalName(name));
		for (const auto& name : onlinePeers) m_serviceOnlinePeers.insert(canonicalName(name));
		m_serviceAllowedRecipients.clear();
		m_serviceAllowedSenders.clear();
		m_servicePolicyVersion = policyVersion;
		for (const auto& name : recipients) m_serviceAllowedRecipients.insert(canonicalName(name));
		for (const auto& name : senders) m_serviceAllowedSenders.insert(canonicalName(name));

		if (!persistServicePolicy())
		{
			m_serviceEnabled = previousEnabled;
			m_serviceVisiblePeers = previousVisiblePeers;
			m_serviceOnlinePeers = previousOnlinePeers;
			m_serviceAllowedRecipients = previousRecipients;
			m_serviceAllowedSenders = previousSenders;
			m_servicePolicyVersion = previousPolicyVersion;
			return true;
		}
		if (server.featureWorkerManager().isWorkerRunning(m_studentConnectFeature.uid()) == false)
		{
			server.featureWorkerManager().sendMessageToUnmanagedSessionWorker(
				FeatureMessage{m_studentConnectFeature.uid(), Command::Initialize});
		}
		server.featureWorkerManager().sendMessageToUnmanagedSessionWorker(
			FeatureMessage{m_studentConnectFeature.uid(), Command::ApplyPolicy}
				.addArgument(Argument::Enabled, m_serviceEnabled)
				.addArgument(Argument::VisiblePeers, sortedValues(m_serviceVisiblePeers))
				.addArgument(Argument::OnlinePeers, onlinePeers)
				.addArgument(Argument::AllowedRecipients, sortedValues(m_serviceAllowedRecipients))
				.addArgument(Argument::AllowedSenders, sortedValues(m_serviceAllowedSenders))
				.addArgument(Argument::PolicyVersion, m_servicePolicyVersion));
		return true;
	}

	if (command == Command::DeliverMessage)
	{
		const auto sender = canonicalName(message.argument(Argument::Sender).toString());
		const auto text = boundedMessage(message.argument(Argument::Text).toString());
		const auto messageId = message.argument(Argument::MessageId).toUuid();
		if (m_serviceEnabled == false || sender.isEmpty() ||
			m_serviceAllowedSenders.contains(sender) == false || text.isEmpty() || messageId.isNull())
		{
			return true;
		}
		if (server.featureWorkerManager().isWorkerRunning(m_studentConnectFeature.uid()) == false)
		{
			server.featureWorkerManager().sendMessageToUnmanagedSessionWorker(
				FeatureMessage{m_studentConnectFeature.uid(), Command::Initialize});
			server.featureWorkerManager().sendMessageToUnmanagedSessionWorker(
				FeatureMessage{m_studentConnectFeature.uid(), Command::ApplyPolicy}
					.addArgument(Argument::Enabled, m_serviceEnabled)
					.addArgument(Argument::VisiblePeers, sortedValues(m_serviceVisiblePeers))
					.addArgument(Argument::OnlinePeers, sortedValues(m_serviceOnlinePeers))
					.addArgument(Argument::AllowedRecipients, sortedValues(m_serviceAllowedRecipients))
					.addArgument(Argument::AllowedSenders, sortedValues(m_serviceAllowedSenders))
					.addArgument(Argument::PolicyVersion, m_servicePolicyVersion));
		}
		FeatureMessage safeMessage{m_studentConnectFeature.uid(), Command::DeliverMessage};
		safeMessage.addArgument(Argument::Sender, message.argument(Argument::Sender).toString().left(255))
			.addArgument(Argument::Text, text)
			.addArgument(Argument::MessageId, messageId);
		server.featureWorkerManager().sendMessageToUnmanagedSessionWorker(safeMessage);
		return true;
	}
	return true;
}

bool StudentConnectFeaturePlugin::handleFeatureMessageFromWorker(VeyonServerInterface& server,
																 const FeatureMessage& message)
{
	if (message.featureUid() != m_studentConnectFeature.uid())
	{
		return false;
	}
	if (message.command<Command>() == Command::PolicyApplied)
	{
		const auto appliedVersion = message.argument(Argument::PolicyVersion).toLongLong();
		if (appliedVersion <= 0 || appliedVersion != m_servicePolicyVersion)
		{
			return true;
		}
		for (auto it = m_masterContexts.begin(); it != m_masterContexts.end();)
		{
			if (it->ioDevice() == nullptr || it->connection() == nullptr ||
				server.isMessageContextAuthorized(*it) == false)
			{
				it = m_masterContexts.erase(it);
				continue;
			}
			server.sendFeatureMessageReply(*it, FeatureMessage{m_studentConnectFeature.uid(), Command::PolicyApplied}
				.addArgument(Argument::PolicyVersion, appliedVersion));
			++it;
		}
		return true;
	}
	if (message.command<Command>() != Command::StudentMessage)
	{
		return true;
	}

	const auto recipients = message.argument(Argument::Recipients).toStringList();
	const auto text = boundedMessage(message.argument(Argument::Text).toString());
	const auto messageId = message.argument(Argument::MessageId).toUuid();
	if (m_serviceEnabled == false || text.isEmpty() || messageId.isNull() ||
		recipients.isEmpty() || recipients.size() > MaximumRecipientsPerMessage ||
		validNameList(recipients) == false || allowStudentMessage() == false)
	{
		return true;
	}
	for (const auto& recipient : recipients)
	{
		if (m_serviceAllowedRecipients.contains(canonicalName(recipient)) == false)
		{
			return true;
		}
	}

	FeatureMessage safeMessage{m_studentConnectFeature.uid(), Command::StudentMessage};
	safeMessage.addArgument(Argument::Recipients, recipients)
		.addArgument(Argument::Text, text)
		.addArgument(Argument::MessageId, messageId);

	for (auto it = m_masterContexts.begin(); it != m_masterContexts.end();)
	{
		if (it->ioDevice() == nullptr || it->connection() == nullptr ||
			server.isMessageContextAuthorized(*it) == false)
		{
			it = m_masterContexts.erase(it);
			continue;
		}
		server.sendFeatureMessageReply(*it, safeMessage);
		++it;
	}
	return true;
}

void StudentConnectFeaturePlugin::sendAsyncFeatureMessages(VeyonServerInterface& server,
															const MessageContext& messageContext)
{
	if (messageContext.ioDevice() == nullptr ||
		server.isMessageContextAuthorized(messageContext) == false)
	{
		return;
	}
	for (auto it = m_masterContexts.begin(); it != m_masterContexts.end();)
	{
		if (it->ioDevice() == nullptr || it->connection() == nullptr ||
			server.isMessageContextAuthorized(*it) == false)
		{
			it = m_masterContexts.erase(it);
		}
		else
		{
			++it;
		}
	}

	const auto alreadyKnown = std::any_of(m_masterContexts.cbegin(), m_masterContexts.cend(),
										  [&messageContext](const MessageContext& context) {
		return context.ioDevice() == messageContext.ioDevice() &&
			context.connection() == messageContext.connection();
	});
	if (!alreadyKnown && m_masterContexts.size() < 32)
	{
		m_masterContexts.append(messageContext);
	}
}

bool StudentConnectFeaturePlugin::isFeatureActive(VeyonServerInterface& server, Feature::Uid featureUid) const
{
	if (featureUid != m_studentConnectFeature.uid())
	{
		return false;
	}

	if (server.featureWorkerManager().isWorkerRunning(m_studentConnectFeature.uid()) == false)
	{
		server.featureWorkerManager().sendMessageToUnmanagedSessionWorker(
			FeatureMessage{m_studentConnectFeature.uid(), Command::Initialize});
		server.featureWorkerManager().sendMessageToUnmanagedSessionWorker(
			FeatureMessage{m_studentConnectFeature.uid(), Command::ApplyPolicy}
				.addArgument(Argument::Enabled, m_serviceEnabled)
				.addArgument(Argument::VisiblePeers, sortedValues(m_serviceVisiblePeers))
				.addArgument(Argument::AllowedRecipients, sortedValues(m_serviceAllowedRecipients))
				.addArgument(Argument::AllowedSenders, sortedValues(m_serviceAllowedSenders))
				.addArgument(Argument::PolicyVersion, m_servicePolicyVersion));
	}
	return server.featureWorkerManager().isWorkerRunning(m_studentConnectFeature.uid());
}

bool StudentConnectFeaturePlugin::handleFeatureMessage(VeyonWorkerInterface& worker, const FeatureMessage& message)
{
	if (message.featureUid() != m_studentConnectFeature.uid())
	{
		return false;
	}

	const auto command = message.command<Command>();
	if (command == Command::Initialize)
	{
		m_worker = &worker;
		showStudentDialog();
		return true;
	}
	if (command == Command::ApplyPolicy)
	{
		m_studentEnabled = message.argument(Argument::Enabled).toBool();
		const auto visiblePeers = message.argument(Argument::VisiblePeers).toStringList();
		const auto onlinePeers = message.argument(Argument::OnlinePeers).toStringList();
		const auto recipients = message.argument(Argument::AllowedRecipients).toStringList();
		const auto senders = message.argument(Argument::AllowedSenders).toStringList();
		m_studentVisiblePeers.clear();
		m_studentOnlinePeers.clear();
		m_studentPeerDisplayNames.clear();
		m_studentAllowedRecipients.clear();
		m_studentAllowedSenders.clear();
		const auto policyVersion = message.argument(Argument::PolicyVersion).toLongLong();
		if (validNameList(visiblePeers) && validNameList(onlinePeers) && validNameList(recipients) && validNameList(senders) && policyVersion > 0)
		{
			for (const auto& name : visiblePeers)
			{
				const auto canonical = canonicalName(name);
				m_studentVisiblePeers.insert(canonical);
				m_studentPeerDisplayNames.insert(
					canonical,
					canonical == QStringLiteral("__veyon_teacher__") ? tr("Docente") : name.trimmed());
			}
			for (const auto& name : onlinePeers)
			{
				m_studentOnlinePeers.insert(canonicalName(name));
			}
			for (const auto& name : recipients)
			{
				m_studentAllowedRecipients.insert(canonicalName(name));
			}
			for (const auto& name : senders)
			{
				m_studentAllowedSenders.insert(canonicalName(name));
			}
		}
		else
		{
			m_studentEnabled = false;
		}
		refreshStudentControls();
		if (m_studentEnabled || (!m_studentEnabled && visiblePeers.isEmpty() && recipients.isEmpty() && senders.isEmpty()))
		{
			worker.sendFeatureMessageReply(
				FeatureMessage{m_studentConnectFeature.uid(), Command::PolicyApplied}
					.addArgument(Argument::PolicyVersion, policyVersion));
		}
		return true;
	}
	if (command == Command::DeliverMessage)
	{
		const auto senderName = message.argument(Argument::Sender).toString().left(255);
		const auto sender = canonicalName(senderName);
		const auto text = boundedMessage(message.argument(Argument::Text).toString());
		if (m_studentEnabled && m_studentAllowedSenders.contains(sender) &&
			sender.isEmpty() == false && text.isEmpty() == false)
		{
			appendStudentText(senderName, text);
			if (m_studentDialog)
			{
				m_studentDialog->showNormal();
				m_studentDialog->raise();
				m_studentDialog->activateWindow();
			}
		}
		return true;
	}
	return true;
}

void StudentConnectFeaturePlugin::showStudentDialog()
{
	if (m_studentDialog)
	{
		refreshStudentControls();
		m_studentDialog->showNormal();
		m_studentDialog->raise();
		m_studentDialog->activateWindow();
		return;
	}

	auto dialog = new StudentConnectDialog;
	dialog->setWindowTitle(tr("Student Connect"));
	dialog->setMinimumSize(780, 520);
	dialog->resize(980, 650);
	dialog->setWindowFlags(Qt::Window | Qt::WindowTitleHint | Qt::WindowSystemMenuHint |
						   Qt::WindowMinMaxButtonsHint | Qt::WindowCloseButtonHint);
	dialog->setStyleSheet(QStringLiteral(
		"QDialog { background: #f3f6fb; }"
		"QLabel#studentConnectHeader { color: #12345a; }"
		"QPushButton { padding: 7px 12px; border: 1px solid #b7c8dc; border-radius: 6px; background: #ffffff; }"
		"QPushButton:hover { background: #e8f2ff; }"
		"QPushButton:disabled { color: #8a96a5; background: #edf0f4; }"
		"QListWidget, QTextEdit, QLineEdit { background: white; border: 1px solid #b7c8dc; border-radius: 6px; padding: 6px; }"
		"QListWidget::item:selected { background: #d7eaff; color: #102b49; }"));

	auto root = new QVBoxLayout(dialog);
	root->setContentsMargins(12, 12, 12, 12);
	root->setSpacing(10);
	auto header = new QHBoxLayout;
	auto title = new QLabel(tr("Student Connect"), dialog);
	title->setObjectName(QStringLiteral("studentConnectHeader"));
	auto titleFont = title->font();
	titleFont.setBold(true);
	titleFont.setPointSize(titleFont.pointSize() + 5);
	title->setFont(titleFont);
	header->addWidget(title);
	header->addStretch(1);
	m_studentStatus = new QLabel(tr("In attesa della connessione al docente..."), dialog);
	m_studentStatus->setWordWrap(true);
	m_studentStatus->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
	header->addWidget(m_studentStatus, 1);
	root->addLayout(header);

	auto body = new QHBoxLayout;
	body->setSpacing(12);
	auto left = new QVBoxLayout;
	auto rosterTitle = new QLabel(tr("Studenti disponibili"), dialog);
	auto rosterFont = rosterTitle->font();
	rosterFont.setBold(true);
	rosterTitle->setFont(rosterFont);
	left->addWidget(rosterTitle);
	m_studentRoster = new QListWidget(dialog);
	m_studentRoster->setSelectionMode(QAbstractItemView::SingleSelection);
	m_studentRoster->setMinimumWidth(245);
	m_studentRoster->setToolTip(tr("Sono selezionabili soltanto i compagni autorizzati dal docente."));
	left->addWidget(m_studentRoster, 1);
	auto refreshButton = new QPushButton(tr("Aggiorna elenco"), dialog);
	left->addWidget(refreshButton);
	auto infoButton = new QPushButton(tr("Informazioni"), dialog);
	left->addWidget(infoButton);
	m_studentPauseButton = new QPushButton(tr("Pausa chat"), dialog);
	left->addWidget(m_studentPauseButton);
	body->addLayout(left, 1);

	auto right = new QVBoxLayout;
	m_studentConversationTitle = new QLabel(tr("Seleziona un compagno autorizzato"), dialog);
	auto conversationFont = m_studentConversationTitle->font();
	conversationFont.setBold(true);
	conversationFont.setPointSize(conversationFont.pointSize() + 1);
	m_studentConversationTitle->setFont(conversationFont);
	right->addWidget(m_studentConversationTitle);
	m_studentTranscript = new QTextEdit(dialog);
	m_studentTranscript->setReadOnly(true);
	m_studentTranscript->setPlaceholderText(tr("Qui compariranno i messaggi della conversazione selezionata."));
	right->addWidget(m_studentTranscript, 1);
	auto inputLayout = new QHBoxLayout;
	m_studentInput = new QLineEdit(dialog);
	m_studentInput->setMaxLength(MaximumMessageLength);
	m_studentInput->setPlaceholderText(tr("Scrivi un messaggio..."));
	m_studentSendButton = new QPushButton(tr("Invia"), dialog);
	m_studentSendButton->setDefault(true);
	m_studentSendButton->setAutoDefault(true);
	inputLayout->addWidget(m_studentInput, 1);
	inputLayout->addWidget(m_studentSendButton);
	right->addLayout(inputLayout);
	body->addLayout(right, 2);
	root->addLayout(body, 1);
	auto footer = new QLabel(tr("La chat e le autorizzazioni sono gestite dal docente tramite Veyon Master."), dialog);
	footer->setStyleSheet(QStringLiteral("color: #536579;"));
	root->addWidget(footer);

	m_studentDialog = dialog;
	connect(m_studentSendButton, &QPushButton::clicked, this, &StudentConnectFeaturePlugin::sendStudentMessage);
	connect(m_studentRoster, &QListWidget::itemSelectionChanged, this, [this]() {
		const auto selected = m_studentRoster ? m_studentRoster->currentItem() : nullptr;
		m_studentActivePeer = selected ? selected->data(Qt::UserRole).toString() : QString();
		refreshStudentConversation();
		refreshStudentControls();
	});
	connect(m_studentInput, &QLineEdit::textChanged, this, &StudentConnectFeaturePlugin::refreshStudentControls);
	connect(refreshButton, &QPushButton::clicked, this, &StudentConnectFeaturePlugin::refreshStudentControls);
	connect(infoButton, &QPushButton::clicked, this, [dialog]() {
		QMessageBox::information(dialog, tr("Informazioni - Student Connect"),
			tr("Student Connect consente di comunicare con i compagni autorizzati dal docente. "
			   "Gli stati Online/Offline sono aggiornati tramite Veyon. "
			   "Le autorizzazioni non possono essere modificate dal PC studente."));
	});
	connect(m_studentPauseButton, &QPushButton::clicked, this, [this]() {
		m_studentPaused = !m_studentPaused;
		if (m_studentPauseButton)
		{
			m_studentPauseButton->setText(m_studentPaused ? tr("Riprendi chat") : tr("Pausa chat"));
		}
		if (m_studentStatus)
		{
			m_studentStatus->setText(m_studentPaused
				? tr("Chat in pausa su questo PC. Non puoi inviare messaggi.")
				: tr("Chat riattivata. Puoi inviare messaggi ai contatti autorizzati."));
		}
		refreshStudentControls();
	});

	if (!m_studentTrayIcon)
	{
		auto trayIcon = new QSystemTrayIcon(this);
		auto icon = QIcon(QStringLiteral(":/studentconnect/studentconnect.png"));
		if (icon.isNull()) icon = QIcon::fromTheme(QStringLiteral("mail-message-new"));
		trayIcon->setIcon(icon);
		trayIcon->setToolTip(tr("Veyon Plus - Student Connect"));
		auto trayMenu = new QMenu(dialog);
		auto openAction = trayMenu->addAction(tr("Apri Student Connect"));
		auto hideAction = trayMenu->addAction(tr("Nascondi finestra"));
		connect(openAction, &QAction::triggered, this, [this]() {
			if (m_studentDialog) { m_studentDialog->showNormal(); m_studentDialog->raise(); m_studentDialog->activateWindow(); }
		});
		connect(hideAction, &QAction::triggered, this, [this]() { if (m_studentDialog) m_studentDialog->hide(); });
		trayIcon->setContextMenu(trayMenu);
		connect(trayIcon, &QSystemTrayIcon::activated, this, [this](QSystemTrayIcon::ActivationReason reason) {
			if (reason == QSystemTrayIcon::Trigger || reason == QSystemTrayIcon::DoubleClick)
			{
				if (m_studentDialog) { m_studentDialog->showNormal(); m_studentDialog->raise(); m_studentDialog->activateWindow(); }
			}
		});
		m_studentTrayIcon = trayIcon;
		trayIcon->show();
	}
	refreshStudentControls();
	dialog->show();
}

void StudentConnectFeaturePlugin::refreshStudentConversation()
{
	if (!m_studentTranscript) return;
	m_studentTranscript->clear();
	const auto peer = m_studentActivePeer;
	if (peer.isEmpty())
	{
		if (m_studentConversationTitle) m_studentConversationTitle->setText(tr("Seleziona un compagno autorizzato"));
		return;
	}
	const auto displayName = m_studentPeerDisplayNames.value(peer, peer);
	const bool online = m_studentOnlinePeers.contains(peer);
	if (m_studentConversationTitle)
	{
		m_studentConversationTitle->setText(tr("Conversazione con: %1  •  %2").arg(displayName, online ? tr("Online") : tr("Offline")));
	}
	for (const auto& line : m_studentConversations.value(peer)) m_studentTranscript->append(line);
	m_studentTranscript->moveCursor(QTextCursor::End);
}

void StudentConnectFeaturePlugin::refreshStudentControls()
{
	if (!m_studentRoster)
	{
		return;
	}

	QStringList previousSelection;
	for (const auto* item : m_studentRoster->selectedItems())
	{
		previousSelection.append(item->data(Qt::UserRole).toString());
	}

	{
		const QSignalBlocker blocker(m_studentRoster);
		m_studentRoster->clear();
		const auto peers = sortedValues(m_studentVisiblePeers);
		for (const auto& peer : peers)
		{
			const bool canSend = m_studentAllowedRecipients.contains(peer);
			const bool canReceive = m_studentAllowedSenders.contains(peer);
			const bool authorized = canSend || canReceive;
			const bool online = m_studentOnlinePeers.contains(peer);
			auto displayName = m_studentPeerDisplayNames.value(peer, peer);
			displayName += online ? tr(" — Online") : tr(" — Offline");
			if (canSend && canReceive)
			{
				displayName += tr(" (reciproco)");
			}
			else if (canSend)
			{
				displayName += tr(" (solo invio)");
			}
			else if (canReceive)
			{
				displayName += tr(" (solo ricezione)");
			}
			else
			{
				displayName += tr(" (non autorizzato)");
			}
			auto* item = new QListWidgetItem(displayName, m_studentRoster);
			item->setData(Qt::UserRole, peer);
			item->setData(Qt::UserRole + 1, online);
			if (authorized)
			{
				item->setFlags(item->flags() | Qt::ItemIsEnabled | Qt::ItemIsSelectable);
				const auto permissionText = canSend && canReceive
					? tr("Comunicazione bidirezionale autorizzata dal docente.")
					: (canSend ? tr("Puoi inviare messaggi a questo contatto.")
							   : tr("Puoi ricevere messaggi da questo contatto; l'invio non è autorizzato."));
				item->setToolTip(permissionText +
					(online ? tr(" Stato: online.") : tr(" Stato: offline; i messaggi non verranno consegnati finché non si riconnette.")));
			}
			else
			{
				item->setFlags(Qt::ItemFlags(Qt::ItemIsEnabled));
				item->setToolTip((canReceive
					? tr("Questo PC può inviarti messaggi, ma tu non sei autorizzato a rispondergli.")
					: tr("Comunicazione non autorizzata dal docente in nessuna direzione.")) +
					(online ? tr(" Stato: online.") : tr(" Stato: offline.")));
			}
			if (authorized && previousSelection.contains(peer))
			{
				item->setSelected(true);
			}
		}
	}
	if (m_studentTrayIcon)
	{
		m_studentTrayIcon->setToolTip(m_studentEnabled ? tr("Student Connect - attivo")
											 : tr("Student Connect - disabilitato"));
	}
	if (m_studentStatus)
	{
		if (!m_studentEnabled)
		{
			m_studentStatus->setText(tr("Chat disabilitata dal docente."));
		}
		else if (m_studentPaused)
		{
			m_studentStatus->setText(tr("Chat in pausa su questo PC. Premi Riprendi chat per inviare messaggi."));
		}
		else if (m_studentVisiblePeers.isEmpty())
		{
			m_studentStatus->setText(tr("Chat abilitata. In attesa dell'elenco dei PC abilitati e del docente."));
		}
		else
		{
			m_studentStatus->setText(tr("Elenco dei PC abilitati e del docente. Puoi selezionare solo i contatti autorizzati dal docente."));
		}
	}
	if (m_studentActivePeer.isEmpty() && m_studentRoster->currentItem())
	{
		m_studentActivePeer = m_studentRoster->currentItem()->data(Qt::UserRole).toString();
	}
	if (m_studentSendButton)
	{
		m_studentSendButton->setEnabled(m_studentEnabled && !m_studentPaused && m_worker &&
			m_studentAllowedRecipients.contains(m_studentActivePeer) && m_studentRoster->currentItem() &&
			m_studentInput && !m_studentInput->text().trimmed().isEmpty());
	}
	if (m_studentInput)
	{
		m_studentInput->setEnabled(m_studentEnabled && !m_studentPaused &&
			m_studentAllowedRecipients.contains(m_studentActivePeer));
	}
	if (m_studentConversationTitle && !m_studentActivePeer.isEmpty())
	{
		const auto displayName = m_studentPeerDisplayNames.value(m_studentActivePeer, m_studentActivePeer);
		m_studentConversationTitle->setText(tr("Conversazione con: %1  •  %2")
			.arg(displayName, m_studentOnlinePeers.contains(m_studentActivePeer) ? tr("Online") : tr("Offline")));
	}
}

void StudentConnectFeaturePlugin::sendStudentMessage()
{
	if (!m_studentRoster || !m_studentInput)
	{
		return;
	}
	if (!m_worker || !m_studentEnabled || m_studentPaused)
	{
		return;
	}
	QStringList recipients;
	for (const auto* item : m_studentRoster->selectedItems())
	{
		const auto name = canonicalName(item->data(Qt::UserRole).toString());
		if (m_studentAllowedRecipients.contains(name))
		{
			recipients.append(name);
		}
	}
	recipients.removeDuplicates();
	const auto text = boundedMessage(m_studentInput->text());
	if (recipients.isEmpty() || recipients.size() > MaximumRecipientsPerMessage || text.isEmpty())
	{
		return;
	}

	const auto messageId = QUuid::createUuid();
	const bool sent = m_worker->sendFeatureMessageReply(
		FeatureMessage{m_studentConnectFeature.uid(), Command::StudentMessage}
			.addArgument(Argument::Recipients, recipients)
			.addArgument(Argument::Text, text)
			.addArgument(Argument::MessageId, messageId));
	if (sent)
	{
		appendStudentText(tr("Tu"), text);
		m_studentInput->clear();
	}
	else
	{
		appendStudentText(tr("Sistema"), tr("Invio non riuscito. Riprova."));
	}
	refreshStudentControls();
}

void StudentConnectFeaturePlugin::appendStudentText(const QString& sender, const QString& text)
{
	const bool local = sender == tr("Tu") || sender == tr("Sistema");
	const auto peer = local ? m_studentActivePeer : canonicalName(sender);
	if (peer.isEmpty()) return;
	if (!local)
	{
		m_studentActivePeer = peer;
		if (m_studentRoster)
		{
			for (int i = 0; i < m_studentRoster->count(); ++i)
			{
				auto* item = m_studentRoster->item(i);
				if (item->data(Qt::UserRole).toString() == peer && !item->isSelected())
				{
					item->setSelected(true);
					break;
				}
			}
		}
	}
	const auto timestamp = QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss"));
	const auto senderLabel = peer == QStringLiteral("__veyon_teacher__") ? tr("Docente") : sender;
	const auto line = QStringLiteral("<span style='color:#536579'>[%1]</span> <b>%2</b>: %3")
		.arg(timestamp, senderLabel.toHtmlEscaped(), text.toHtmlEscaped());
	auto& history = m_studentConversations[peer];
	history.append(line);
	while (history.size() > 500) history.removeFirst();
	if (m_studentActivePeer == peer) refreshStudentConversation();
}

bool StudentConnectFeaturePlugin::allowStudentMessage()
{
	const auto now = QDateTime::currentMSecsSinceEpoch();
	while (!m_studentMessageTimes.isEmpty() && now - m_studentMessageTimes.first() >= MessageRateWindowMs)
	{
		m_studentMessageTimes.removeFirst();
	}
	if (m_studentMessageTimes.size() >= MaximumMessagesPerWindow)
	{
		return false;
	}
	m_studentMessageTimes.append(now);
	return true;
}
