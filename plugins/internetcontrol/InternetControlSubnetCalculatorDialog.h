// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <QDialog>

class QLabel;
class QLineEdit;

class InternetControlSubnetCalculatorDialog final : public QDialog
{
public:
	explicit InternetControlSubnetCalculatorDialog(QWidget* parent = nullptr);

private:
	void calculate();

	QLineEdit* m_address = nullptr;
	QLineEdit* m_mask = nullptr;
	QLabel* m_result = nullptr;
};
