#include "openpgp.h"
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QProgressDialog>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTimer>

namespace OpenPgp {
QString program()
{
#ifdef Q_OS_MACOS
    for (const QString path : {"/usr/local/bin/gpg", "/opt/homebrew/bin/gpg", "/usr/local/MacGPG2/bin/gpg2"})
        if (QFileInfo(path).isExecutable()) return path;
#endif
    const QString onPath = QStandardPaths::findExecutable("gpg");
#ifdef Q_OS_WIN
    if (onPath.isEmpty()) {
        for (const auto &variable : {"ProgramFiles", "ProgramFiles(x86)"}) {
            const auto root = qEnvironmentVariable(variable);
            if (root.isEmpty()) continue;
            const auto candidate = root + "/GnuPG/bin/gpg.exe";
            if (QFileInfo(candidate).isFile()) return candidate;
        }
    }
#endif
    return onPath;
}

static bool invoke(QWidget *parent, QStringList args, const QByteArray &input, QByteArray *output, QString *error)
{
    const auto exe = program();
    if (exe.isEmpty()) { *error = QObject::tr("Install GnuPG to use OpenPGP."); return false; }
    QProcess p;
    QEventLoop loop;
    QProgressDialog progress(QObject::tr("Waiting for GnuPG…"),QObject::tr("Cancel"),0,0,parent);
    progress.setWindowTitle(QObject::tr("OpenPGP")); progress.setWindowModality(Qt::ApplicationModal);
    progress.setMinimumDuration(350);
    progress.setValue(0);
    QTimer timer; timer.setSingleShot(true);
    bool stopped = false;
    auto cancel = [&] { stopped = true; p.kill(); };
    QObject::connect(&timer,&QTimer::timeout,&loop,cancel);
    QObject::connect(&progress,&QProgressDialog::canceled,&loop,cancel);
    QObject::connect(&p,&QProcess::finished,&loop,&QEventLoop::quit);
    QObject::connect(&p,&QProcess::errorOccurred,&loop,[&](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart) loop.quit();
    });
    QObject::connect(&p,&QProcess::started,&loop,[&]{ if (stopped) { p.kill(); return; } p.write(input); p.closeWriteChannel(); });
    p.setStandardErrorFile(QProcess::nullDevice());
    args = QStringList{"--no-options","--batch","--no-tty","--no-auto-key-retrieve","--no-auto-key-import"} + args;
    p.start(exe,args); timer.start(120000); loop.exec();
    *output = p.readAllStandardOutput();
    if (stopped || p.error() == QProcess::FailedToStart || p.exitStatus()!=QProcess::NormalExit || p.exitCode()!=0) {
        *error = stopped ? QObject::tr("OpenPGP operation cancelled or timed out.") : QObject::tr("GnuPG could not complete the operation.");
        return false;
    }
    return true;
}

static bool fingerprintValid(const QString &value)
{
    static const QRegularExpression re(QStringLiteral("^(?:[a-fA-F0-9]{40}|[a-fA-F0-9]{64})$"));
    return re.match(value).hasMatch();
}

bool prepare(QWidget *parent, QByteArray &body, const QString &fingerprint, const QString &address,
             bool includeKey, bool sign, QString *error)
{
    if (!includeKey && !sign) return true;
    QString key = fingerprint.simplified().remove(' ');
    if (key.isEmpty()) {
        QByteArray listing;
        const bool listed = invoke(parent,{"--with-colons","--list-keys","--","<"+address+">"},{},&listing,error);
        QStringList matches;
        bool primary = false;
        for (const auto &line : listing.split('\n')) {
            const auto fields = line.split(':');
            if (fields.first()=="pub") primary=true;
            else if (fields.first()=="sub") primary=false;
            else if (primary && fields.first()=="fpr") { matches << QString::fromLatin1(fields.value(9)); primary=false; }
        }
        if (!listed || matches.size()!=1) {
            if (listed || !program().isEmpty()) *error = QObject::tr("Choose your key by entering its full fingerprint in Settings → Profiles.");
            return false;
        }
        key=matches.first();
    }
    if (!fingerprintValid(key)) { *error=QObject::tr("Enter a full OpenPGP key fingerprint in Settings → Profiles."); return false; }
    QByteArray prepared=body;
    if (includeKey) {
        QByteArray armor;
        if (!invoke(parent,{"--armor","--export-options","export-minimal","--export","--",key},{},&armor,error) ||
            !armor.startsWith("-----BEGIN PGP PUBLIC KEY BLOCK-----")) {
            if (error->isEmpty()) *error=QObject::tr("The selected public key is unavailable.");
            return false;
        }
        prepared += "\n\n" + armor;
    }
    if (sign) {
        QByteArray signedBody;
        if (!invoke(parent,{"--armor","--local-user",key,"--output","-","--clear-sign"},prepared,&signedBody,error)) {
            *error += QObject::tr(" Check your signing key and GnuPG passphrase prompt."); return false;
        }
        if (!isClearSigned(signedBody)) { *error=QObject::tr("GnuPG returned no complete signed body."); return false; }
        prepared=signedBody;
    }
    body=prepared;
    return true;
}

bool isClearSigned(const QByteArray &body)
{
    return body.startsWith("-----BEGIN PGP SIGNED MESSAGE-----") &&
           body.trimmed().endsWith("-----END PGP SIGNATURE-----") &&
           body.count("-----BEGIN PGP SIGNATURE-----")==1;
}

QString displayText(QString text, bool showKeys)
{
    if (!text.contains("-----BEGIN PGP PUBLIC KEY BLOCK-----")) return text;
    if (showKeys) {
        // Clear-signing dash-escapes armor delimiters. Show copyable key armor,
        // while keeping the original bytes for signature verification.
        if (text.startsWith("-----BEGIN PGP SIGNED MESSAGE-----")) {
            text.replace("\n- -----BEGIN PGP PUBLIC KEY BLOCK-----", "\n-----BEGIN PGP PUBLIC KEY BLOCK-----");
            text.replace("\n- -----END PGP PUBLIC KEY BLOCK-----", "\n-----END PGP PUBLIC KEY BLOCK-----");
        }
        return text;
    }
    static const QRegularExpression block(QStringLiteral(
        R"(^(?:- )?-----BEGIN PGP PUBLIC KEY BLOCK-----\r?\n(?:[A-Za-z-]+:[^\r\n]*\r?\n)*\r?\n(?:[A-Za-z0-9+/=]+\r?\n)+(?:- )?-----END PGP PUBLIC KEY BLOCK-----\r?$)"),
        QRegularExpression::MultilineOption);
    return text.replace(block,QObject::tr("[OpenPGP public key hidden]"));
}

QString verify(QWidget *parent, const QByteArray &body, QByteArray *verifiedText)
{
    verifiedText->clear();
    if (!isClearSigned(body)) return QObject::tr("This article does not contain a complete inline cleartext signature.");
    QTemporaryDir temp;
    if (!temp.isValid()) return QObject::tr("Could not create a temporary verification file.");
    const auto path=temp.filePath("verified");
    QByteArray status;
    QString error;
    const bool ok=invoke(parent,{"--status-fd","1","--output",path,"--verify","-"},body,&status,&error);
    QString signer;
    for (const auto &line : status.split('\n')) {
        if (line.startsWith("[GNUPG:] NO_PUBKEY ")) return QObject::tr("Unknown signing key. Verify its fingerprint independently and import it into GnuPG to check this signature.");
        if (line.startsWith("[GNUPG:] BADSIG ")) return QObject::tr("Invalid signature. The signed text did not verify.");
        for (const QByteArray state : {"EXPSIG","EXPKEYSIG","REVKEYSIG","ERRSIG","FAILURE"})
            if (line.startsWith("[GNUPG:] "+state+" ")) return QObject::tr("Signature verification failed or the signing key is expired or revoked.");
        if (line.startsWith("[GNUPG:] VALIDSIG ")) signer=QString::fromLatin1(line.split(' ').value(2));
    }
    QFile f(path);
    if (!ok || !fingerprintValid(signer) || !f.open(QIODevice::ReadOnly)) return error.isEmpty() ? QObject::tr("Could not verify this signature.") : error;
    *verifiedText=f.readAll();
    return QObject::tr("Valid signature for the body text. Signing fingerprint: %1. The From and Subject headers are outside the signature.").arg(signer);
}
}
