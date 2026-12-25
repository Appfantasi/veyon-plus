// SPDX-License-Identifier: GPL-2.0-or-later
#include "InternetControlSubnetCalculatorDialog.h"

#include "InternetControlSubnetCalculator.h"

#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QVBoxLayout>

InternetControlSubnetCalculatorDialog::InternetControlSubnetCalculatorDialog(QWidget* parent) :
	QDialog(parent)
{
	setWindowTitle(tr("Calcolatore subnet IPv4"));
	setMinimumWidth(440);

	auto* layout = new QVBoxLayout(this);
	auto* form = new QFormLayout;
	m_address = new QLineEdit(QStringLiteral("192.168.10.25"), this);
	m_address->setPlaceholderText(tr("Es. 192.168.10.25"));
	m_mask = new QLineEdit(QStringLiteral("255.255.255.0"), this);
	m_mask->setPlaceholderText(tr("Es. 255.255.255.0 oppure /24"));
	form->addRow(tr("Indirizzo IPv4:"), m_address);
	form->addRow(tr("Subnet mask / prefisso:"), m_mask);
	layout->addLayout(form);

	m_result = new QLabel(tr("Inserisci indirizzo e maschera, poi premi Calcola."), this);
	m_result->setWordWrap(true);
	m_result->setTextInteractionFlags(Qt::TextSelectableByMouse);
	layout->addWidget(m_result);

	auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
	auto* calculateButton = buttons->addButton(tr("Calcola"), QDialogButtonBox::ActionRole);
	connect(calculateButton, &QPushButton::clicked, this, [this]() { calculate(); });
	connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
	layout->addWidget(buttons);
}

void InternetControlSubnetCalculatorDialog::calculate()
{
	InternetControlSubnetCalculator::Result result;
	QString error;
	if (!InternetControlSubnetCalculator::calculateIPv4(m_address->text(), m_mask->text(),
														 &result, &error))
	{
		m_result->setText(tr("Errore: %1").arg(error));
		return;
	}

	m_result->setText(tr("Subnet: %1\nIndirizzo di rete: %2\nBroadcast: %3\n"
						 "Primo host: %4\nUltimo host: %5\n"
						 "Indirizzi totali: %6\nHost utilizzabili: %7")
		.arg(result.cidr, result.network, result.broadcast, result.firstHost,
			 result.lastHost)
		.arg(result.totalAddresses)
		.arg(result.usableHosts));
}
