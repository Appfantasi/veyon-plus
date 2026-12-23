// SPDX-License-Identifier: GPL-2.0-or-later

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QtTest>

#include "ClassroomChatAttachmentReceiver.h"


class ClassroomChatAttachmentReceiverTest final : public QObject
{
	Q_OBJECT

private Q_SLOTS:
	void savesAttachmentWithBinarySha256()
	{
		QTemporaryDir documents;
		QVERIFY(documents.isValid());

		const QByteArray payload("Classroom Chat attachment payload");
		QCryptographicHash hash(QCryptographicHash::Sha256);
		hash.addData(payload);
		const auto digest = hash.result();
		QCOMPARE(digest.size(), 32);

		ClassroomChatAttachmentReceiver receiver(documents.path());
		const auto transferId = QUuid::createUuid();

		QVERIFY(receiver.begin(transferId, QStringLiteral("sample.bin"), payload.size(), digest,
			ClassroomChatAttachmentReceiver::Destination::IncomingTeacherFiles) ==
			ClassroomChatAttachmentReceiver::Result::Success);
		QVERIFY(receiver.append(transferId, 0, payload) ==
			ClassroomChatAttachmentReceiver::Result::Success);

		QString savedPath;
		QVERIFY(receiver.finish(transferId, &savedPath) ==
			ClassroomChatAttachmentReceiver::Result::Success);
		QVERIFY(QFileInfo::exists(savedPath));
		QVERIFY(QDir::fromNativeSeparators(savedPath).contains(QStringLiteral("Chat Classroom/File ricevuti dal docente")));

		QFile savedFile(savedPath);
		QVERIFY(savedFile.open(QIODevice::ReadOnly));
		QCOMPARE(savedFile.readAll(), payload);
		QCOMPARE(receiver.activeTransferCount(), 0);
	}

	void migratesLegacyEnglishFoldersWithoutLosingFiles()
	{
		QTemporaryDir documents;
		QVERIFY(documents.isValid());

		const auto oldDirectory = QDir(documents.path()).filePath(
			QStringLiteral("Veyon Plus/Classroom Chat/Incoming teacher files"));
		QVERIFY(QDir().mkpath(oldDirectory));
		QFile oldFile(QDir(oldDirectory).filePath(QStringLiteral("previous.txt")));
		QVERIFY(oldFile.open(QIODevice::WriteOnly));
		QCOMPARE(oldFile.write("previous attachment"), qint64(19));
		oldFile.close();

		const QByteArray payload("new attachment");
		QCryptographicHash hash(QCryptographicHash::Sha256);
		hash.addData(payload);

		ClassroomChatAttachmentReceiver receiver(documents.path());
		const auto transferId = QUuid::createUuid();
		QVERIFY(receiver.begin(transferId, QStringLiteral("new.txt"), payload.size(), hash.result(),
			ClassroomChatAttachmentReceiver::Destination::IncomingTeacherFiles) ==
			ClassroomChatAttachmentReceiver::Result::Success);
		QVERIFY(receiver.append(transferId, 0, payload) ==
			ClassroomChatAttachmentReceiver::Result::Success);

		QString savedPath;
		QVERIFY(receiver.finish(transferId, &savedPath) ==
			ClassroomChatAttachmentReceiver::Result::Success);
		QVERIFY(QDir::fromNativeSeparators(savedPath).contains(QStringLiteral("Chat Classroom/File ricevuti dal docente")));
		QVERIFY(QFileInfo::exists(QDir(QFileInfo(savedPath).absolutePath()).filePath(
			QStringLiteral("previous.txt"))));
	}
	void migratesLegacyFilesWhenBothRootsAlreadyExist()
	{
		QTemporaryDir documents;
		QVERIFY(documents.isValid());

		const auto localizedRoot = QDir(documents.path()).filePath(QStringLiteral("Veyon Plus/Chat Classroom"));
		const auto legacyDirectory = QDir(documents.path()).filePath(
			QStringLiteral("Veyon Plus/Classroom Chat/Incoming teacher files"));
		QVERIFY(QDir().mkpath(localizedRoot));
		QVERIFY(QDir().mkpath(legacyDirectory));

		QFile oldFile(QDir(legacyDirectory).filePath(QStringLiteral("from-english.txt")));
		QVERIFY(oldFile.open(QIODevice::WriteOnly));
		QCOMPARE(oldFile.write("legacy attachment"), qint64(17));
		oldFile.close();

		const QByteArray payload("new attachment");
		QCryptographicHash hash(QCryptographicHash::Sha256);
		hash.addData(payload);
		ClassroomChatAttachmentReceiver receiver(documents.path());
		const auto transferId = QUuid::createUuid();
		QCOMPARE(receiver.begin(transferId, QStringLiteral("new.txt"), payload.size(), hash.result(),
			ClassroomChatAttachmentReceiver::Destination::IncomingTeacherFiles),
			ClassroomChatAttachmentReceiver::Result::Success);
		QCOMPARE(receiver.append(transferId, 0, payload), ClassroomChatAttachmentReceiver::Result::Success);
		QString savedPath;
		QCOMPARE(receiver.finish(transferId, &savedPath), ClassroomChatAttachmentReceiver::Result::Success);

		QVERIFY(QFileInfo::exists(QDir(QFileInfo(savedPath).absolutePath()).filePath(QStringLiteral("from-english.txt"))));
		QVERIFY(QFileInfo::exists(savedPath));
	}

};


QTEST_GUILESS_MAIN(ClassroomChatAttachmentReceiverTest)

#include "ClassroomChatAttachmentReceiverTest.moc"
