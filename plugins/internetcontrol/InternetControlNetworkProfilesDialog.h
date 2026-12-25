// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QDialog>
#include <QStringList>
class QComboBox; class QLineEdit; class QTextEdit;
class InternetControlNetworkProfilesDialog final : public QDialog
{
public:
 explicit InternetControlNetworkProfilesDialog(QWidget* parent = nullptr);
 QStringList subnets() const;
private:
 void loadProfile(); void saveProfile(); void removeProfile(); void detectLocalNetworks();
 bool validateSubnets(QStringList* normalized, QString* error) const;
 QComboBox* m_profiles = nullptr; QLineEdit* m_profileName = nullptr; QTextEdit* m_subnets = nullptr;
};
