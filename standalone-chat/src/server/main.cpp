#include "common/ChatPolicy.h"
#include "server/ChatAccountStore.h"
#include "server/ChatNetworkServer.h"

#include <QCommandLineParser>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QHostAddress>
#include <QStandardPaths>
#include <QSsl>
#include <QSslCertificate>
#include <QSslConfiguration>
#include <QSslKey>
#include <QSslSocket>
#include <QTextStream>

#include <iostream>
#include <string>

#ifdef Q_OS_WIN
#  include <windows.h>
#else
#  include <termios.h>
#  include <unistd.h>
#endif

static QString readHiddenPassword(const QString& prompt)
{
    QTextStream output(stdout);
    output << prompt << Qt::flush;
#ifdef Q_OS_WIN
    HANDLE input = GetStdHandle(STD_INPUT_HANDLE);
    DWORD oldMode = 0;
    const bool changed = GetConsoleMode(input, &oldMode)
        && SetConsoleMode(input, oldMode & ~ENABLE_ECHO_INPUT);
    std::string value;
    std::getline(std::cin, value);
    if (changed) {
        SetConsoleMode(input, oldMode);
        output << Qt::endl;
    }
#else
    termios oldState{};
    const bool changed = tcgetattr(STDIN_FILENO, &oldState) == 0;
    if (changed) {
        termios newState = oldState;
        newState.c_lflag &= static_cast<tcflag_t>(~ECHO);
        tcsetattr(STDIN_FILENO, TCSAFLUSH, &newState);
    }
    std::string value;
    std::getline(std::cin, value);
    if (changed) {
        tcsetattr(STDIN_FILENO, TCSAFLUSH, &oldState);
        output << Qt::endl;
    }
#endif
    return QString::fromUtf8(value.data(), static_cast<qsizetype>(value.size()));
}

int main(int argc, char* argv[])
{
    QCoreApplication app(argc, argv);
    QCoreApplication::setOrganizationName(QStringLiteral("Appfantasi"));
    QCoreApplication::setApplicationName(QStringLiteral("LANChatServer"));
    QCoreApplication::setApplicationVersion(QStringLiteral("0.2.0"));

    QCommandLineParser parser;
    parser.setApplicationDescription(
        QStringLiteral("Server autonomo LAN Chat: TLS obbligatorio, account SQLite."));
    parser.addHelpOption();
    parser.addVersionOption();

    QCommandLineOption addAccountOption(
        QStringList{QStringLiteral("add-account")},
        QStringLiteral("Crea un account locale e termina."),
        QStringLiteral("username"));
    QCommandLineOption roleOption(
        QStringList{QStringLiteral("role")},
        QStringLiteral("Ruolo del nuovo account: teacher oppure student."),
        QStringLiteral("role"));
    QCommandLineOption certificateOption(
        QStringList{QStringLiteral("certificate"), QStringLiteral("cert")},
        QStringLiteral("Certificato server PEM."),
        QStringLiteral("file"));
    QCommandLineOption keyOption(
        QStringList{QStringLiteral("private-key"), QStringLiteral("key")},
        QStringLiteral("Chiave privata RSA PEM del server."),
        QStringLiteral("file"));
    QCommandLineOption portOption(
        QStringList{QStringLiteral("port")},
        QStringLiteral("Porta TCP TLS (predefinita 38473)."),
        QStringLiteral("port"),
        QStringLiteral("38473"));
    parser.addOption(addAccountOption);
    parser.addOption(roleOption);
    parser.addOption(certificateOption);
    parser.addOption(keyOption);
    parser.addOption(portOption);
    parser.process(app);

    const QString dataDirectory =
        QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    if (dataDirectory.isEmpty() || !QDir().mkpath(dataDirectory)) {
        QTextStream(stderr) << "Errore: impossibile creare la cartella dati del server.\n";
        return 2;
    }

    ChatAccountStore accounts;
    const QString accountDatabase = dataDirectory + QStringLiteral("/lan-chat-accounts.sqlite");
    if (!accounts.openDatabase(accountDatabase)) {
        QTextStream(stderr) << "Errore database account: " << accounts.databaseError() << Qt::endl;
        return 3;
    }

    if (parser.isSet(addAccountOption)) {
        const QString username = parser.value(addAccountOption).trimmed();
        const QString role = parser.value(roleOption).trimmed().toLower();
        if (username.isEmpty() || (role != QStringLiteral("teacher")
                                   && role != QStringLiteral("student"))) {
            QTextStream(stderr) << "Uso: lan-chat-server --add-account NOME --role teacher|student\n";
            return 2;
        }
        const QString first = readHiddenPassword(QStringLiteral("Password (minimo 12 caratteri): "));
        const QString second = readHiddenPassword(QStringLiteral("Ripeti password: "));
        if (first != second) {
            QTextStream(stderr) << "Le password non coincidono.\n";
            return 2;
        }
        if (!accounts.addAccount(username, first, role == QStringLiteral("teacher"))) {
            QTextStream(stderr) << "Creazione account non riuscita: "
                                << accounts.databaseError() << Qt::endl;
            return 4;
        }
        QTextStream(stdout) << "Account creato: " << username << " (" << role << ")\n";
        return 0;
    }

    bool portOk = false;
    const uint portValue = parser.value(portOption).toUInt(&portOk);
    if (!portOk || portValue == 0 || portValue > 65535
        || !parser.isSet(certificateOption) || !parser.isSet(keyOption)) {
        QTextStream(stderr)
            << "Avvio: lan-chat-server --certificate server.crt --private-key server.key [--port 38473]\n"
            << "Prima crea gli account con --add-account NOME --role teacher|student.\n";
        return 2;
    }

    QFile certificateFile(parser.value(certificateOption));
    QFile keyFile(parser.value(keyOption));
    if (!certificateFile.open(QIODevice::ReadOnly) || !keyFile.open(QIODevice::ReadOnly)) {
        QTextStream(stderr) << "Errore: impossibile leggere certificato o chiave privata.\n";
        return 5;
    }
    const QList<QSslCertificate> certificates =
        QSslCertificate::fromData(certificateFile.readAll(), QSsl::Pem);
    const QSslKey privateKey(keyFile.readAll(), QSsl::Rsa, QSsl::Pem, QSsl::PrivateKey);
    if (certificates.isEmpty() || certificates.first().isNull() || privateKey.isNull()) {
        QTextStream(stderr) << "Errore: certificato PEM o chiave privata RSA non validi.\n";
        return 5;
    }
    if (!QSslSocket::supportsSsl()) {
        QTextStream(stderr) << "Errore: backend TLS non disponibile su questo sistema.\n";
        return 6;
    }

    QSslConfiguration tls = QSslConfiguration::defaultConfiguration();
    tls.setProtocol(QSsl::SecureProtocols);
    tls.setLocalCertificate(certificates.first());
    tls.setPrivateKey(privateKey);
    tls.setPeerVerifyMode(QSslSocket::VerifyNone);

    ChatPolicy policy;
    ChatNetworkServer server(&policy);
    server.setAuthenticator([&accounts](const QString& username, const QString& password) {
        const ChatAccountStore::Account account = accounts.authenticate(username, password);
        return ChatNetworkServer::AuthResult{account.userId, account.administrator};
    });
    server.setTlsConfiguration(tls);
    if (!server.start(QHostAddress::AnyIPv4, static_cast<quint16>(portValue))) {
        QTextStream(stderr) << "Avvio server non riuscito. Controlla certificato, database e porta.\n";
        return 7;
    }

    QTextStream(stdout)
        << "LAN Chat server attivo su tutte le interfacce IPv4, porta TLS "
        << portValue << ".\n"
        << "Per fermarlo premi Ctrl+C.\n";
    QObject::connect(&app, &QCoreApplication::aboutToQuit, &server, &ChatNetworkServer::stop);
    return app.exec();
}
