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

		QFile savedFile(savedPath);
		QVERIFY(savedFile.open(QIODevice::ReadOnly));
		QCOMPARE(savedFile.readAll(), payload);
		QCOMPARE(receiver.activeTransferCount(), 0);
	}

	void rejectsAttachmentWithModifiedPayload()
	{
		QTemporaryDir documents;
		QVERIFY(documents.isValid());

		const QByteArray originalPayload("original payload");
		const QByteArray modifiedPayload("modified payload");
		QCOMPARE(originalPayload.size(), modifiedPayload.size());

		QCryptographicHash hash(QCryptographicHash::Sha256);
		hash.addData(originalPayload);

		ClassroomChatAttachmentReceiver receiver(documents.path());
		const auto transferId = QUuid::createUuid();

		QVERIFY(receiver.begin(transferId, QStringLiteral("tampered.bin"), originalPayload.size(), hash.result(),
			ClassroomChatAttachmentReceiver::Destination::IncomingTeacherFiles) ==
			ClassroomChatAttachmentReceiver::Result::Success);
		QVERIFY(receiver.append(transferId, 0, modifiedPayload) ==
			ClassroomChatAttachmentReceiver::Result::Success);

		QVERIFY(receiver.finish(transferId) ==
			ClassroomChatAttachmentReceiver::Result::HashMismatch);
		QCOMPARE(receiver.activeTransferCount(), 0);

		const auto outputDirectory = QDir(documents.path()).filePath(
			QStringLiteral("Veyon Plus/Classroom Chat/Incoming teacher files"));
		QVERIFY(QDir(outputDirectory).entryList(QDir::Files | QDir::NoDotAndDotDot).isEmpty());
	}
};


QTEST_GUILESS_MAIN(ClassroomChatAttachmentReceiverTest)

#include "ClassroomChatAttachmentReceiverTest.moc"
