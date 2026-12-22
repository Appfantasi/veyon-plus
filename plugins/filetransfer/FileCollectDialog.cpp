// SPDX-FileCopyrightText: 2025-2026 Tobias Junghans <tobydox@veyon.io>
// SPDX-License-Identifier: GPL-2.0-or-later

#include <QDesktopServices>
#include <QFileDialog>
#include <QInputDialog>
#include <QMessageBox>
#include <QPushButton>
#include <QSaveFile>
#include <QTextStream>
#include <QScreen>

#include "FileCollectController.h"
#include "FileCollectDialog.h"
#include "FileCollectTreeModel.h"
#include "FileSystemBrowser.h"
#include "Filesystem.h"
#include "ProgressItemDelegate.h"

#include "ui_FileCollectDialog.h"

FileCollectDialog::FileCollectDialog(FileCollectController* controller, QWidget* parent) :
	QDialog(parent),
	ui(new Ui::FileCollectDialog),
	m_controller(controller),
	m_model(new FileCollectTreeModel(controller, this))
{
	ui->setupUi(this);
	ui->buttonBox->button(QDialogButtonBox::Ok)->setText(tr("Start"));

	ui->collectionsTreeView->setItemDelegateForColumn(int(FileCollectTreeModel::Column::Progress),
													  new ProgressItemDelegate(ui->collectionsTreeView));
	ui->collectionsTreeView->setModel(m_model);

	// Initialize source directory from controller / default config
	ui->sourceDirectoryEdit->setText(m_controller->collectSourceDirectory());

	// Initialize file pattern
	ui->filePatternEdit->setText(m_controller->filePattern());

	// Initialize destination directory
	ui->destinationDirectoryEdit->setText(m_controller->destinationDirectory());

	connect(ui->browseDestinationDirectoryButton, &QAbstractButton::clicked, this, [this]() {
		const auto dir = QFileDialog::getExistingDirectory(this, tr("Select destination directory"),
														   ui->destinationDirectoryEdit->text());
		if (dir.isEmpty() == false)
		{
			ui->destinationDirectoryEdit->setText(dir);
			m_controller->setDestinationDirectory(dir);
		}
	});

	connect(m_controller, &FileCollectController::overallProgressChanged, this, [this]() {
		ui->progressBar->setValue(m_controller->overallProgress());
	});

	connect(m_controller, &FileCollectController::started, this, [this]() {
		// disable settings during transfer
		ui->settingsGroupBox->setEnabled(false);

		ui->buttonBox->setStandardButtons(QDialogButtonBox::Cancel);
	});

	connect(m_controller, &FileCollectController::finished, this, [this]() {
		finishCollection();
	});

	const auto availableSize = screen()->availableSize();
	move(availableSize.width() / 8, availableSize.height() / 8);
	resize(availableSize * 3 / 4);
}



FileCollectDialog::~FileCollectDialog()
{
	delete ui;
}



void FileCollectDialog::start()
{
	switch (m_controller->collectionDirectory())
	{
	case FileCollectController::CollectionDirectory::PromptUserForName:
	{
		const auto collectionName = QInputDialog::getText(this, tr("Enter collection name"),
														  tr("Please enter a name for this file collection:"));
		if (collectionName.isEmpty())
		{
			return;
		}

		m_controller->setCollectionName(collectionName);
		break;
	}
	case FileCollectController::CollectionDirectory::DateTimeSubdirectory:
		m_controller->setCollectionName(QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd_HHmm")));
		break;
	default:
		break;
	}

	// Pass source directory and file pattern to controller
	const auto sourceDir = ui->sourceDirectoryEdit->text().trimmed();
	if (sourceDir.isEmpty() == false)
	{
		m_controller->setCollectSourceDirectory(sourceDir);
	}

	const auto filePattern = ui->filePatternEdit->text().trimmed();
	if (filePattern.isEmpty() == false)
	{
		m_controller->setFilePattern(filePattern);
	}

	// Apply the selected recursion mode. Default keeps the configured policy,
	// while the other choices explicitly override it for this collection.
	auto subfolderHandling = FileCollectController::SubfolderHandling::Default;
	switch (ui->subfolderHandlingComboBox->currentIndex())
	{
	case 1:
		subfolderHandling = FileCollectController::SubfolderHandling::NonRecursive;
		break;
	case 2:
		subfolderHandling = FileCollectController::SubfolderHandling::Recursive;
		break;
	default:
		break;
	}
	m_controller->setSubfolderHandling(subfolderHandling);

	if (VeyonCore::filesystem().ensurePathExists(m_controller->outputDirectory()) == false)
	{
		QMessageBox::critical(this, tr("Output directory creation failed"),
							  tr("The output directory \"%1\" does not exist and could not be created. "
								 "Please check the configuration and the file permissions for the configured destination directory.")
								  .arg(m_controller->outputDirectory()));
		return;
	}

	if (m_controller->collections().isEmpty())
	{
		finishCollection();
		return;
	}

	m_controller->start();
}


void FileCollectDialog::updateCollectionSummary()
{
	int completedCollections = 0;
	int emptyCollections = 0;
	int cancelledCollections = 0;
	int totalFiles = 0;
	int processedFiles = 0;
	int notCollectedFiles = 0;
	int notConnectedComputers = 0;
	int computersWithoutUser = 0;

	for (const auto& collection : m_controller->collections())
	{
		totalFiles += collection.files.size();
		processedFiles += collection.processedFilesCount;
		notCollectedFiles += collection.notCollectedFilesCount();
		if (collection.isCancelled())
		{
			++cancelledCollections;
		}
		else if (collection.state == FileCollection::State::Finished && collection.files.isEmpty())
		{
			++emptyCollections;
		}
		else if (collection.state == FileCollection::State::Finished && collection.notCollectedFilesCount() == 0)
		{
			++completedCollections;
		}
	}

	for (const auto& computer : m_controller->skippedComputers())
	{
		if (computer.reason == FileCollectController::SkippedComputerReason::NotConnected)
		{
			++notConnectedComputers;
		}
		else
		{
			++computersWithoutUser;
		}
	}

	const auto skippedComputers = m_controller->skippedComputers().size();
	const auto selectedComputers = m_controller->collections().size() + skippedComputers;
	ui->collectionSummaryLabel->setText(tr(
		"PC selezionati/considerati: %1\\n"
		"PC inclusi nella raccolta: %2\\n"
		"PC esclusi dalla raccolta: %3\\n"
		"  Non connessi/non raggiungibili: %4\\n"
		"  Senza utente rilevato: %5\\n"
		"Consegne acquisite senza errori: %6\\n"
		"PC senza file da raccogliere: %7\\n"
		"Raccolte interrotte: %8\\n"
		"File individuati: %9\\n"
		"File elaborati: %10\\n"
		"File non acquisiti: %11\\n\\n"
		"La raccolta considera solo i PC connessi e con un utente collegato.")
		.arg(selectedComputers)
		.arg(m_controller->collections().size())
		.arg(skippedComputers)
		.arg(notConnectedComputers)
		.arg(computersWithoutUser)
		.arg(completedCollections)
		.arg(emptyCollections)
		.arg(cancelledCollections)
		.arg(totalFiles)
		.arg(processedFiles)
		.arg(notCollectedFiles));
	ui->collectionSummaryLabel->show();
}



void FileCollectDialog::finishCollection()
{
	showFailedFiles();
	ui->settingsGroupBox->setEnabled(false);
	updateCollectionSummary();
	writeCollectionReport();

	ui->buttonBox->setStandardButtons(QDialogButtonBox::Open | QDialogButtonBox::Close);

	const auto darkSuffix = VeyonCore::useDarkMode() ? QStringLiteral("-dark") : QString();
	ui->buttonBox->button(QDialogButtonBox::Open)->setText(tr("Open output directory"));
	ui->buttonBox->button(QDialogButtonBox::Open)->setIcon(QIcon(QStringLiteral(":/core/document-open%1.png").arg(darkSuffix)));
}


void FileCollectDialog::writeCollectionReport()
{
	const auto reportPath = FileCollectController::unusedFilePath(
		m_controller->outputDirectory() + QDir::separator() + QStringLiteral("Riepilogo_consegne.csv"));
	if (reportPath.isEmpty())
	{
		QMessageBox::warning(this, tr("Report not saved"),
							 tr("A unique file name for the collection report could not be created."));
		return;
	}

	QSaveFile report(reportPath);
	if (report.open(QIODevice::WriteOnly | QIODevice::Text) == false)
	{
		QMessageBox::warning(this, tr("Report not saved"),
							 tr("The collection report could not be opened: %1").arg(report.errorString()));
		return;
	}

	QTextStream stream(&report);
	#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
	stream.setEncoding(QStringConverter::Utf8);
	#else
	stream.setCodec("UTF-8");
	#endif
	const auto csv = [](const QString& value) {
		QString escaped(value);
		escaped.replace(QLatin1Char('"'), QStringLiteral("\"\""));
		escaped.prepend(QLatin1Char('"'));
		escaped.append(QLatin1Char('"'));
		return escaped;
	};
	const auto writeRow = [&stream, &csv](const QStringList& values) {
		QStringList fields;
		fields.reserve(values.size());
		for (const auto& value : values)
		{
			fields.append(csv(value));
		}
		stream << fields.join(QLatin1Char(';')) << QLatin1Char('\n');
	};

	writeRow({tr("Computer"), tr("User"), tr("Login"), tr("Completed at"), tr("Status"),
			  tr("Collected files"), tr("Collected bytes"), tr("Listed files"),
			  tr("File not collected"), tr("Reason")});

	for (const auto& collection : m_controller->collections())
	{
		const auto status = collection.isCancelled() ? tr("Interrupted") :
			(collection.files.isEmpty() ? tr("No files") :
			 (collection.notCollectedFilesCount() > 0 ? tr("Partial") : tr("Completed")));
		const auto completedAt = collection.completedAt.isValid() ?
			collection.completedAt.toString(Qt::ISODate) : QString{};
		writeRow({collection.computerName, collection.name, collection.userLoginName,
				  completedAt, status, QString::number(collection.collectedFilesCount),
				  QString::number(collection.collectedBytes), QString::number(collection.files.size()),
				  {}, {}});

		for (int index = 0; index < collection.files.size(); ++index)
		{
			if (collection.isNotCollectedFile(index))
			{
				writeRow({collection.computerName, collection.name, collection.userLoginName,
						  completedAt, status, {}, {}, {},
						  collection.files.value(index), collection.notCollectedReason(index)});
			}
		}
	}

	for (const auto& computer : m_controller->skippedComputers())
	{
		const auto reason = computer.reason == FileCollectController::SkippedComputerReason::NotConnected ?
			tr("Not connected or unreachable") : tr("No logged-on user detected");
		writeRow({computer.computerName, computer.userFullName, computer.userLoginName,
				  {}, tr("Excluded"), {}, {}, {}, {}, reason});
	}

	if (report.commit() == false)
	{
		QMessageBox::warning(this, tr("Report not saved"),
							 tr("The collection report could not be saved: %1").arg(report.errorString()));
		return;
	}

	ui->collectionSummaryLabel->setText(ui->collectionSummaryLabel->text() +
		QStringLiteral("\n") + tr("Report saved: %1").arg(reportPath));
}



void FileCollectDialog::showFailedFiles()
{
	int failedFilesCount = 0;
	bool cancelled = false;
	int row = 0;
	for (const auto& collection : m_controller->collections())
	{
		if (collection.notCollectedFilesCount() > 0)
		{
			failedFilesCount += collection.notCollectedFilesCount();
			ui->collectionsTreeView->expand(m_model->index(row, 0));
		}
		cancelled |= collection.isCancelled();
		++row;
	}

	if (cancelled)
	{
		// the number of files is not known for computers that did not list their files yet
		ui->failedFilesLabel->setText(tr("<b>Warning:</b> The collection was cancelled. Files that were not "
										 "collected are marked in the list above."));
		ui->failedFilesLabel->show();
	}
	else if (failedFilesCount > 0)
	{
		ui->failedFilesLabel->setText(failedFilesCount == 1 ?
										  tr("<b>Warning:</b> 1 file could not be collected. It is marked in the list above, "
											 "the reason is shown as tooltip.") :
										  tr("<b>Warning:</b> %1 files could not be collected. They are marked in the list above, "
											 "the reason is shown as tooltip.")
											  .arg(failedFilesCount));
		ui->failedFilesLabel->show();
	}
}



void FileCollectDialog::openOutputDirectory()
{
	QDesktopServices::openUrl(QUrl::fromLocalFile(m_controller->outputDirectory() + QDir::separator()));
}



void FileCollectDialog::accept()
{
	if (ui->buttonBox->standardButtons().testFlag(QDialogButtonBox::Open))
	{
		openOutputDirectory();
	}
	else
	{
		start();
	}
}



void FileCollectDialog::reject()
{
	if (m_controller->isRunning())
	{
		m_controller->stop();
		ui->buttonBox->setStandardButtons(QDialogButtonBox::Close);
	}
	else
	{
		QDialog::reject();
	}
}
