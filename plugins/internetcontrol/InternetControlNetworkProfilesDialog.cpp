// SPDX-License-Identifier: GPL-2.0-or-later
#include "InternetControlNetworkProfilesDialog.h"
#include <QComboBox>
#include <QAbstractSocket>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHostAddress>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QNetworkAddressEntry>
#include <QNetworkInterface>
#include <QPushButton>
#include <QSettings>
#include <QTextEdit>
#include <QVBoxLayout>
#include <QHBoxLayout>
namespace {
QStringList names(QSettings& s) { s.beginGroup(QStringLiteral("Profiles")); auto n=s.childGroups(); s.endGroup(); return n; }
}
InternetControlNetworkProfilesDialog::InternetControlNetworkProfilesDialog(QWidget* parent):QDialog(parent)
{
 setWindowTitle(tr("Reti attendibili e profili laboratorio")); setMinimumSize(560,440);
 auto* layout=new QVBoxLayout(this); auto* form=new QFormLayout;
 m_profiles=new QComboBox(this); m_profileName=new QLineEdit(this); m_subnets=new QTextEdit(this);
 m_subnets->setPlaceholderText(tr("Una subnet per riga, ad esempio:\n192.168.10.0/24\n10.20.0.0/16\nfd00:1234::/64")); m_subnets->setAcceptRichText(false);
 form->addRow(tr("Profilo:"),m_profiles); form->addRow(tr("Nome laboratorio:"),m_profileName); layout->addLayout(form);
 layout->addWidget(new QLabel(tr("Subnet attendibili (IPv4/IPv6 CIDR, una per riga):"),this)); layout->addWidget(m_subnets,1);
 auto* actions=new QHBoxLayout; auto* detect=new QPushButton(tr("Rileva reti locali"),this); auto* save=new QPushButton(tr("Salva profilo"),this); auto* remove=new QPushButton(tr("Elimina profilo"),this);
 actions->addWidget(detect); actions->addWidget(save); actions->addWidget(remove); layout->addLayout(actions);
 auto* buttons=new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel,this); layout->addWidget(buttons);
 connect(m_profiles,&QComboBox::currentTextChanged,this,[this](){loadProfile();});
 connect(detect,&QPushButton::clicked,this,[this](){detectLocalNetworks();}); connect(save,&QPushButton::clicked,this,[this](){saveProfile();}); connect(remove,&QPushButton::clicked,this,[this](){removeProfile();});
 connect(buttons,&QDialogButtonBox::accepted,this,[this](){QStringList n; QString e; if(!validateSubnets(&n,&e)){QMessageBox::warning(this,tr("Subnet non valida"),e);return;} accept();});
 connect(buttons,&QDialogButtonBox::rejected,this,&QDialog::reject);
 QSettings s(QSettings::IniFormat,QSettings::UserScope,QStringLiteral("VeyonPlus"),QStringLiteral("InternetControl")); for(const auto& n:names(s))m_profiles->addItem(n);
 if(m_profiles->count()==0){m_profiles->addItem(tr("Laboratorio predefinito"));m_profileName->setText(tr("Laboratorio predefinito"));} else loadProfile();
}
QStringList InternetControlNetworkProfilesDialog::subnets() const { QStringList out; QString error; validateSubnets(&out, &error); return out; }
void InternetControlNetworkProfilesDialog::loadProfile(){const auto n=m_profiles->currentText();if(n.isEmpty())return;QSettings s(QSettings::IniFormat,QSettings::UserScope,QStringLiteral("VeyonPlus"),QStringLiteral("InternetControl"));s.beginGroup(QStringLiteral("Profiles/%1").arg(n));m_profileName->setText(s.value(QStringLiteral("name"),n).toString());m_subnets->setPlainText(s.value(QStringLiteral("subnets")).toStringList().join(QLatin1Char('\n')));s.endGroup();}
bool InternetControlNetworkProfilesDialog::validateSubnets(QStringList* out,QString* error)const{
 if (!out)
  return false;
 out->clear();
 const auto lines = m_subnets->toPlainText().split(QLatin1Char('\n'), Qt::SkipEmptyParts);
 for(const auto& raw:lines){const auto t=raw.trimmed();if(t.isEmpty())continue;const auto subnet=QHostAddress::parseSubnet(t);if(subnet.first.isNull()||subnet.second<=0){if(error)*error=tr("Subnet non valida: %1").arg(t);return false;}out->append(QStringLiteral("%1/%2").arg(subnet.first.toString()).arg(subnet.second));}
 out->removeDuplicates();if(out->size()>32){if(error)*error=tr("Puoi configurare al massimo 32 subnet per profilo.");return false;}if(error)error->clear();return true;
}
void InternetControlNetworkProfilesDialog::saveProfile(){
 const auto n=m_profileName->text().trimmed();if(n.isEmpty() || n.contains(QStringLiteral("/")) || n.contains(QChar(92))){QMessageBox::warning(this,tr("Profilo"),tr("Inserisci un nome valido per il laboratorio."));return;}
 QStringList normalized;QString error;if(!validateSubnets(&normalized,&error)){QMessageBox::warning(this,tr("Subnet non valida"),error);return;}
 QSettings s(QSettings::IniFormat,QSettings::UserScope,QStringLiteral("VeyonPlus"),QStringLiteral("InternetControl"));s.beginGroup(QStringLiteral("Profiles/%1").arg(n));s.setValue(QStringLiteral("name"),n);s.setValue(QStringLiteral("subnets"),normalized);s.endGroup();s.sync();
 if(s.status()!=QSettings::NoError){QMessageBox::critical(this,tr("Profilo"),tr("Impossibile salvare il profilo."));return;}
 if (m_profiles->findText(n) < 0)
  m_profiles->addItem(n);
 m_profiles->setCurrentText(n);
 m_subnets->setPlainText(normalized.join(QLatin1Char('\n')));
}
void InternetControlNetworkProfilesDialog::removeProfile(){
 const auto n=m_profiles->currentText();if(n.isEmpty())return;if(QMessageBox::question(this,tr("Elimina profilo"),tr("Eliminare il profilo %1?").arg(n))!=QMessageBox::Yes)return;
 QSettings s(QSettings::IniFormat,QSettings::UserScope,QStringLiteral("VeyonPlus"),QStringLiteral("InternetControl"));s.remove(QStringLiteral("Profiles/%1").arg(n));const int i=m_profiles->currentIndex();m_profiles->removeItem(i);
 if(m_profiles->count()==0){m_profiles->addItem(tr("Laboratorio predefinito"));m_profileName->clear();m_subnets->clear();}
}
void InternetControlNetworkProfilesDialog::detectLocalNetworks(){
 QStringList found;for(const auto& iface:QNetworkInterface::allInterfaces()){
 if(!(iface.flags()&QNetworkInterface::IsUp)||!(iface.flags()&QNetworkInterface::IsRunning)||(iface.flags()&QNetworkInterface::IsLoopBack))continue;
 for(const auto& entry:iface.addressEntries()){const auto a=entry.ip();const int p=entry.prefixLength();if(a.isNull()||p<0||a.isLoopback()||a.isLinkLocal())continue;found.append(QStringLiteral("%1/%2").arg(a.toString()).arg(p));}}
 found.removeDuplicates();if(found.isEmpty()){QMessageBox::information(this,tr("Rilevamento reti"),tr("Nessuna subnet rilevata sulle interfacce attive."));return;}
 m_subnets->setPlainText(found.join(QLatin1Char('\n')));QMessageBox::information(this,tr("Rilevamento reti"),tr("Rilevate %1 reti. Controlla l'elenco: può includere VPN o reti non scolastiche. Salva solo quelle attendibili.").arg(found.size()));
}
