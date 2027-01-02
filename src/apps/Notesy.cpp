// SPDX-License-Identifier: LicenseRef-REE-2.0
#include "apps/Notesy.h"

#include "core/DiagLog.h"
#include "core/Launcher.h"
#include "core/NotesyModels.h"
#include "core/NotesyPersona.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>
#include <QUrl>

namespace hop {

namespace {
QVariantMap message(const QString &role, const QString &text, bool pending = false)
{
    return {{QStringLiteral("role"), role}, {QStringLiteral("text"), text}, {QStringLiteral("pending"), pending}};
}
QString asPath(const QString &s) { return s.startsWith(QLatin1String("file:")) ? QUrl(s).toLocalFile() : s; }
} // namespace

Notesy::Notesy(AppNet *net, QObject *parent) : QObject(parent), m_net(net)
{
    m_idle.setSingleShot(true);
    m_idle.setInterval(10 * 60 * 1000);                              // an unused engine is stopped after ten minutes: the memory goes back
    connect(&m_idle, &QTimer::timeout, this, [this] { if (!busy() && m_backend) m_backend->stop(); });
    setBackend(new LlamaServerBackend);
    m_greetPick = int(QDateTime::currentSecsSinceEpoch() % 1000);
}

Notesy::~Notesy() { if (m_backend) m_backend->stop(); }

void Notesy::setBackend(LlmBackend *b)
{
    if (m_backend) m_backend->stop();
    m_backend.reset(b);
    connect(b, &LlmBackend::ready, this, [this] { m_loading = false; if (m_quickId) doQuick(); else doChat(); emit changed(); });
    connect(b, &LlmBackend::startFailed, this, [this](const QString &why) { m_loading = false; if (m_quickId) finishQuick(why); else finishReply(why); });
    connect(b, &LlmBackend::token, this, [this](const QString &piece) {
        bool runaway = false;
        if (m_quickId) { m_quickText = NotesyPersona::appendReplyPiece(m_quickText, piece, &m_blankRun, &runaway); if (runaway) { m_backend->cancelChat(); finishQuick({}); } return; }
        if (!m_thinking || m_messages.isEmpty()) return;
        QVariantMap last = m_messages.last().toMap();
        if (!last.value(QStringLiteral("pending")).toBool()) return;
        last.insert(QStringLiteral("text"), NotesyPersona::appendReplyPiece(last.value(QStringLiteral("text")).toString(), piece, &m_blankRun, &runaway));
        m_messages.last() = last;
        emit messagesChanged();
        if (runaway) { m_backend->cancelChat(); finishReply({}); }      // only blank space for a long while: she is done
    });
    connect(b, &LlmBackend::replyDone, this, [this] { if (m_quickId) finishQuick({}); else finishReply({}); });
    connect(b, &LlmBackend::replyFailed, this, [this](const QString &why) { if (m_quickId) finishQuick(why); else finishReply(why); });
    emit changed();
}

// ---- the profile -------------------------------------------------------------------------------------------------------------------

QString Notesy::sidecar() const { return m_dir.isEmpty() ? QString() : m_dir + QStringLiteral("/notesy.json"); }

void Notesy::setProfileDir(const QString &dir)
{
    unload();
    m_dir = dir;
    load();
    emit changed(); emit messagesChanged();
}

void Notesy::unload()
{
    if (m_backend) m_backend->stop();
    ++m_dlRun;
    if (m_net) m_net->close(QStringLiteral("ai"));
    m_download.clear();
    m_dir.clear(); m_model.clear(); m_enginePath.clear(); m_error.clear(); m_folders.clear(); m_messages.clear();
    m_thinking = m_loading = false;
    emit changed(); emit messagesChanged(); emit downloadChanged();
}

void Notesy::load()
{
    QFile f(sidecar());
    if (!sidecar().isEmpty() && f.open(QIODevice::ReadOnly)) {
        const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
        m_model = o.value(QStringLiteral("model")).toString();
        m_enginePath = o.value(QStringLiteral("engine")).toString();
        for (const QJsonValue &v : o.value(QStringLiteral("folders")).toArray()) if (QFileInfo(v.toString()).isDir()) m_folders << v.toString();
        for (const QJsonValue &v : o.value(QStringLiteral("messages")).toArray()) {
            const QJsonObject m = v.toObject();
            const QString role = m.value(QStringLiteral("role")).toString();
            if ((role == QLatin1String("user") || role == QLatin1String("assistant")) && !m.value(QStringLiteral("text")).toString().isEmpty())
                m_messages << message(role, m.value(QStringLiteral("text")).toString());
        }
    }
    ensureGreeting();
}

void Notesy::save() const
{
    if (sidecar().isEmpty()) return;
    QJsonArray msgs;
    const int from = qMax(0, int(m_messages.size()) - kKeep);
    for (int i = from; i < m_messages.size(); ++i) {
        const QVariantMap m = m_messages[i].toMap();
        if (m.value(QStringLiteral("pending")).toBool()) continue;
        msgs.append(QJsonObject{{QStringLiteral("role"), m.value(QStringLiteral("role")).toString()}, {QStringLiteral("text"), m.value(QStringLiteral("text")).toString()}});
    }
    QJsonObject o{{QStringLiteral("model"), m_model}, {QStringLiteral("engine"), m_enginePath}, {QStringLiteral("folders"), QJsonArray::fromStringList(m_folders)}, {QStringLiteral("messages"), msgs}};
    QSaveFile f(sidecar());                                           // on this computer only: never exported
    if (!f.open(QIODevice::WriteOnly)) return;
    f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    f.write(QJsonDocument(o).toJson(QJsonDocument::Compact));
    f.commit();
}

void Notesy::ensureGreeting()
{
    if (m_messages.isEmpty()) m_messages << message(QStringLiteral("assistant"), NotesyPersona::greeting(m_greetPick++));
}

void Notesy::resetAll()
{
    if (m_thinking || m_loading || m_quickId) { if (m_quickId) cancelQuick(); stopReply(); }
    if (m_backend) m_backend->stop();                                  // whatever the engine kept of the talk goes with it
    m_messages.clear();
    m_error.clear();
    ensureGreeting();
    save();
    emit messagesChanged(); emit changed();
}

bool Notesy::deleteMessage(int index)
{
    if (busy() || index < 0 || index >= m_messages.size()) return false;
    m_messages.removeAt(index);
    m_error.clear();
    ensureGreeting();
    save();
    emit messagesChanged(); emit changed();
    return true;
}

bool Notesy::editMessage(int index, const QString &text)
{
    const QString t = text.trimmed();
    if (busy() || t.isEmpty() || index < 0 || index >= m_messages.size()) return false;
    QVariantMap m = m_messages.at(index).toMap();
    m.insert(QStringLiteral("text"), t.left(8000));
    m_messages[index] = m;
    save();
    emit messagesChanged();
    return true;
}

bool Notesy::editAndResend(int index, const QString &text)
{
    const QString t = text.trimmed();
    if (busy() || t.isEmpty() || index < 0 || index >= m_messages.size()) return false;
    if (m_messages.at(index).toMap().value(QStringLiteral("role")).toString() != QLatin1String("user")) return false;
    while (m_messages.size() > index) m_messages.removeLast();         // what came after is no longer true
    emit messagesChanged();
    send(t);
    return true;
}

bool Notesy::regenerate()
{
    if (busy()) return false;
    int lastUser = -1;
    for (int i = int(m_messages.size()) - 1; i >= 0; --i)
        if (m_messages.at(i).toMap().value(QStringLiteral("role")).toString() == QLatin1String("user")) { lastUser = i; break; }
    if (lastUser < 0) return false;                                    // nothing was said to her yet
    const QString ask = m_messages.at(lastUser).toMap().value(QStringLiteral("text")).toString();
    while (m_messages.size() > lastUser) m_messages.removeLast();      // her old answer goes, and she answers again
    emit messagesChanged();
    send(ask);
    return true;
}

QString Notesy::command(const QString &text)
{
    static const QRegularExpression cmd(QStringLiteral("^/([a-zA-Z]+)\\s*(.*)$"));
    if (!text.startsWith(QLatin1Char('/'))) return {};                  // (a line that starts with a space is chat, even if a slash follows)
    const QRegularExpressionMatch m = cmd.match(text.trimmed());
    if (!m.hasMatch()) return {};
    const QString c = m.captured(1).toLower();
    if (c == QLatin1String("help"))
        return QStringLiteral("/reset wipes the whole chat and what she remembers of it, /new starts a fresh chat, /delete removes the last message, /retry makes her answer again. Start a line with a space to say something that begins with a slash.");
    if (busy()) return QStringLiteral("wait until she has finished, or press stop");
    if (c == QLatin1String("reset") || c == QLatin1String("wipe")) { resetAll(); return QStringLiteral("everything is wiped: the chat and what she remembered of it"); }
    if (c == QLatin1String("new") || c == QLatin1String("clear")) { newChat(); return QStringLiteral("a fresh chat"); }
    if (c == QLatin1String("delete") || c == QLatin1String("del")) {
        if (m_messages.size() <= 1 && m_messages.last().toMap().value(QStringLiteral("role")).toString() == QLatin1String("assistant")) return QStringLiteral("there is nothing to delete");
        deleteMessage(int(m_messages.size()) - 1);
        return QStringLiteral("the last message is deleted");
    }
    if (c == QLatin1String("retry") || c == QLatin1String("regenerate")) return regenerate() ? QStringLiteral("answering again") : QStringLiteral("there is nothing to answer again yet");
    return QStringLiteral("I do not know /%1. Try /help.").arg(c);
}

void Notesy::newChat()
{
    if (m_thinking || m_loading) stopReply();
    m_messages.clear();
    m_error.clear();
    ensureGreeting();
    save();
    emit messagesChanged(); emit changed();
}

// ---- models and the engine -----------------------------------------------------------------------------------------------------------

QStringList Notesy::dirs() const { return NotesyModels::searchDirs(m_folders); }
QString Notesy::dormsFolder() const { return QFileInfo(NotesyModels::dormsDir()).isDir() ? NotesyModels::dormsDir() : QString(); }
int Notesy::ramGb() const { return NotesyModels::totalRamGb(); }

QString Notesy::sizeText(qint64 bytes) const { return QStringLiteral("%1 GB").arg(bytes / 1e9, 0, 'f', 1); }

QString Notesy::modelPath() const
{
    if (!m_model.isEmpty() && QFileInfo(m_model).isFile()) return m_model;
    // none chosen (or it is gone): the biggest model that fits this computer's memory
    const QList<NotesyModels::ModelFile> all = NotesyModels::list(dirs());
    const int ram = ramGb();
    QString best;
    qint64 bestSize = -1;
    for (const NotesyModels::ModelFile &m : all) {
        if (ram > 0 && m.bytes / 1e9 * 1.3 > ram) continue;
        if (m.bytes > bestSize) { best = m.path; bestSize = m.bytes; }
    }
    if (best.isEmpty() && !all.isEmpty()) best = all.first().path;
    return best;
}

QString Notesy::modelName() const { return QFileInfo(modelPath()).completeBaseName(); }
QString Notesy::engine() const { return m_backend ? m_backend->findServer(m_enginePath) : QString(); }

QVariantList Notesy::models() const
{
    QVariantList out;
    const QString chosen = modelPath();
    for (const NotesyModels::ModelFile &m : NotesyModels::list(dirs()))
        out << QVariantMap{{QStringLiteral("file"), m.file}, {QStringLiteral("path"), m.path}, {QStringLiteral("where"), m.where},
                           {QStringLiteral("sizeText"), sizeText(m.bytes)}, {QStringLiteral("chosen"), m.path == chosen}};
    return out;
}

QVariantList Notesy::presets() const
{
    QVariantList out;
    QStringList have;
    for (const NotesyModels::ModelFile &m : NotesyModels::list(dirs())) have << m.file.toLower();
    const QString rec = NotesyModels::recommendedFor(ramGb());
    for (const NotesyModels::Preset &p : NotesyModels::presets())
        out << QVariantMap{{QStringLiteral("id"), p.id}, {QStringLiteral("label"), p.label}, {QStringLiteral("blurb"), p.blurb},
                           {QStringLiteral("sizeText"), QStringLiteral("%1 GB").arg(p.sizeGb, 0, 'f', 1)}, {QStringLiteral("minRam"), p.minRamGb},
                           {QStringLiteral("installed"), have.contains(p.file.toLower())}, {QStringLiteral("recommended"), p.id == rec}, {QStringLiteral("note"), p.note}};
    return out;
}

QString Notesy::downloadFolder() const
{
    auto writable = [](const QString &d) { return QFileInfo(d).isDir() && QFileInfo(d).isWritable(); };
    if (writable(dormsFolder())) return dormsFolder();            // the models Dorms uses too: nothing is downloaded twice
    for (const QString &f : m_folders) if (writable(f)) return f;
    return NotesyModels::ownDir();
}

QString Notesy::chooseModel(const QString &pathIn)
{
    const QString path = asPath(pathIn);
    if (!QFileInfo(path).isFile() || !path.toLower().endsWith(QLatin1String(".gguf"))) return QStringLiteral("that is not a .gguf model file");
    m_model = QFileInfo(path).absoluteFilePath();
    if (m_backend && m_backend->running() && m_backend->runningModel() != m_model) m_backend->stop();
    m_error.clear();
    save();
    emit changed();
    return {};
}

QString Notesy::addFolder(const QString &pathIn)
{
    const QString path = QDir::cleanPath(asPath(pathIn));
    if (!QFileInfo(path).isDir()) return QStringLiteral("that folder is not there");
    if (m_folders.contains(path)) return QStringLiteral("that folder is already in the list");
    m_folders << path;
    save();
    emit changed();
    return {};
}

void Notesy::removeFolder(const QString &path)
{
    if (m_folders.removeAll(path) == 0) return;                   // (only the entry in the list: nothing on the disk is touched)
    save();
    emit changed();
}

QString Notesy::setEnginePath(const QString &pathIn)
{
    const QString path = asPath(pathIn);
    if (!path.isEmpty()) {
        const QString why = Launcher::problemWith(path);
        if (!why.isEmpty()) return why;
    }
    m_enginePath = path;
    if (m_backend) m_backend->stop();
    save();
    emit changed();
    return {};
}

void Notesy::refresh() { emit changed(); }

QString Notesy::removeModel(const QString &path)
{
    const QFileInfo fi(path);
    if (!fi.absoluteFilePath().startsWith(NotesyModels::ownDir() + QLatin1Char('/')) || !path.toLower().endsWith(QLatin1String(".gguf")))
        return QStringLiteral("only models downloaded into Hop-tunes' own folder can be removed here: yours and Dorms' are never touched");
    if (m_backend && m_backend->runningModel() == fi.absoluteFilePath()) m_backend->stop();
    if (!QFile::remove(fi.absoluteFilePath())) return QStringLiteral("that model could not be removed");
    if (m_model == fi.absoluteFilePath()) { m_model.clear(); save(); }
    emit changed();
    return {};
}

// ---- the chat ------------------------------------------------------------------------------------------------------------------------

QString Notesy::state() const
{
    if (m_thinking) return QStringLiteral("thinking");
    if (m_loading) return QStringLiteral("loading");
    if (modelPath().isEmpty()) return QStringLiteral("nomodel");
    if (engine().isEmpty()) return QStringLiteral("noengine");
    return QStringLiteral("idle");
}

void Notesy::send(const QString &text)
{
    const QString t = text.trimmed();
    if (t.isEmpty() || busy()) return;
    m_error.clear();
    if (modelPath().isEmpty()) { m_error = QStringLiteral("I need a model file first: pick one or download one in settings > AI."); emit changed(); return; }
    if (engine().isEmpty()) { m_error = QStringLiteral("I need my engine program (llama-server) first: see settings > AI."); emit changed(); return; }
    m_messages << message(QStringLiteral("user"), t) << message(QStringLiteral("assistant"), {}, true);
    save();
    m_idle.stop();
    emit messagesChanged();
    if (m_backend->running() && m_backend->runningModel() == modelPath()) doChat();
    else startEngineThenChat();
    emit changed();
}

void Notesy::startEngineThenChat()
{
    m_loading = true;
    m_backend->start(engine(), modelPath(), kCtx);
}

void Notesy::doChat()
{
    if (m_messages.isEmpty() || !m_messages.last().toMap().value(QStringLiteral("pending")).toBool()) return;   // she was stopped while loading
    m_thinking = true; m_blankRun = 0;
    QJsonArray arr{QJsonObject{{QStringLiteral("role"), QStringLiteral("system")}, {QStringLiteral("content"), NotesyPersona::systemPrompt()}}};
    const int end = int(m_messages.size()) - 1;                       // not the empty answer being written
    for (int i = qMax(0, end - 16); i < end; ++i) {
        const QVariantMap m = m_messages[i].toMap();
        arr.append(QJsonObject{{QStringLiteral("role"), m.value(QStringLiteral("role")).toString()}, {QStringLiteral("content"), m.value(QStringLiteral("text")).toString()}});
    }
    m_backend->chat(arr);
    emit changed();
}

int Notesy::quick(const QString &where, const QString &text)
{
    const QString t = text.trimmed().right(700);
    if (t.isEmpty() || busy() || modelPath().isEmpty() || engine().isEmpty()) return 0;
    m_quickId = ++m_quickSeq;
    m_quickWhere = where.left(600);
    m_quickAsk = t;
    m_quickText.clear();
    m_idle.stop();
    if (m_backend->running() && m_backend->runningModel() == modelPath()) doQuick();
    else { m_loading = true; m_backend->start(engine(), modelPath(), kCtx); }
    emit changed();
    return m_quickId;
}

void Notesy::doQuick()
{
    if (!m_quickId) return;                                           // cancelled while loading
    m_thinking = true; m_blankRun = 0;
    m_backend->chat(QJsonArray{QJsonObject{{QStringLiteral("role"), QStringLiteral("system")}, {QStringLiteral("content"), NotesyPersona::quickPrompt(m_quickWhere)}},
                               QJsonObject{{QStringLiteral("role"), QStringLiteral("user")}, {QStringLiteral("content"), m_quickAsk}}});
    emit changed();
}

void Notesy::finishQuick(const QString &err)
{
    const int id = m_quickId;
    if (!id) return;
    QString text = m_quickText.trimmed();
    const int nl = text.indexOf(QLatin1Char('\n'));
    if (nl > 0) text = text.left(nl).trimmed();                       // one line: a chat line is not a speech
    if (text.size() > 200) text = text.left(200).trimmed();
    m_quickId = 0; m_quickText.clear();
    m_thinking = m_loading = false;
    m_idle.start();
    emit changed();
    emit quickDone(id, err.isEmpty() ? text : QString(), err.isEmpty() && text.isEmpty() ? QStringLiteral("she had nothing to say") : err);
}

void Notesy::cancelQuick()
{
    if (!m_quickId) return;
    if (m_loading) m_backend->stop(); else if (m_thinking) m_backend->cancelChat();
    finishQuick(QStringLiteral("stopped"));
}

void Notesy::finishReply(const QString &err)
{
    const bool was = m_thinking || m_loading;
    m_thinking = m_loading = false;
    if (!m_messages.isEmpty()) {
        QVariantMap last = m_messages.last().toMap();
        if (last.value(QStringLiteral("pending")).toBool()) {
            if (last.value(QStringLiteral("text")).toString().trimmed().isEmpty()) m_messages.removeLast();
            else { last.insert(QStringLiteral("pending"), false); m_messages.last() = last; }
        }
    }
    if (was && err.isEmpty() && !m_messages.isEmpty() && m_messages.last().toMap().value(QStringLiteral("role")).toString() == QLatin1String("user"))
        m_error = QStringLiteral("I had nothing to say that time. Try again?");
    else m_error = err;
    save();
    m_idle.start();
    emit messagesChanged(); emit changed();
}

void Notesy::stopReply()
{
    if (m_loading) { m_backend->stop(); }
    else if (m_thinking) m_backend->cancelChat();
    finishReply({});
}

// ---- downloads (through the gateway: app "ai") ---------------------------------------------------------------------------------------------

QString Notesy::downloadPreset(const QString &id)
{
    const NotesyModels::Preset *p = NotesyModels::presetById(id);
    return p ? startDownload(p->url, p->file, p->id) : QStringLiteral("that model is not on the list");
}

QString Notesy::downloadUrl(const QString &url, const QString &file) { return startDownload(url.trimmed(), file.trimmed(), {}); }

QString Notesy::startDownload(const QString &url, const QString &file, const QString &presetId)
{
    if (m_download.value(QStringLiteral("state")).toString() == QLatin1String("running")) return QStringLiteral("a download is already running");
    const QString bad = NotesyModels::fileNameProblem(file);
    if (!bad.isEmpty()) return bad;
    QString why;
    if (!AppNet::urlAllowed(QStringLiteral("ai"), QUrl(url), &why))
        return QStringLiteral("model downloads must be secure (https) links on huggingface.co or archive.org (%1). For any other place, download the file yourself and put it in a model folder.").arg(why);
    if (!m_net || !m_net->allowed(QStringLiteral("ai")))
        return QStringLiteral("allow Notesy to use the internet for model downloads first (settings > AI): it is used for nothing else");
    const QString dir = downloadFolder();
    if (!QDir().mkpath(dir)) return QStringLiteral("could not make the models folder");
    for (const NotesyModels::ModelFile &m : NotesyModels::list(dirs())) if (m.file.compare(file, Qt::CaseInsensitive) == 0) return QStringLiteral("you already have that model");
    m_dlUrl = url; m_dlFile = file; m_dlPreset = presetId;
    m_dlPart = dir + QLatin1Char('/') + file + QStringLiteral(".part");
    m_dlHave = QFileInfo(m_dlPart).size();                            // carries on from a part that is already there
    m_dlTotal = 0;
    ++m_dlRun;
    m_net->open(QStringLiteral("ai"));
    const NotesyModels::Preset *p = NotesyModels::presetById(presetId);
    m_download = {{QStringLiteral("state"), QStringLiteral("running")}, {QStringLiteral("file"), file}, {QStringLiteral("label"), p ? p->label : file},
                  {QStringLiteral("downloaded"), m_dlHave}, {QStringLiteral("total"), p ? qint64(p->sizeGb * 1e9) : 0}, {QStringLiteral("error"), QString()}};
    DiagLog::note(QStringLiteral("notesy: a model download started"));
    emit downloadChanged();
    nextSlice();
    return {};
}

void Notesy::nextSlice()
{
    NetLimits l;
    l.maxBody = kSlice + 1024 * 1024;
    l.timeoutMs = 120000;
    l.rangeStart = m_dlHave;
    l.rangeLength = kSlice;
    const quint64 run = m_dlRun;
    QPointer<Notesy> self(this);
    m_net->get(QStringLiteral("ai"), QUrl(m_dlUrl), [self, run](NetReply r) {
        if (!self || run != self->m_dlRun) return;
        const QString stoppedHint = QStringLiteral(" Press download again to carry on from where it got to.");
        const bool end416 = r.status == 416 && self->m_dlHave > 0;      // asked past the end: the file is complete
        if (!end416) {
            if (!r.error.isEmpty()) { self->endDownload(QStringLiteral("failed"), r.error + stoppedHint); return; }
            if (r.status == 200 && self->m_dlHave > 0) { self->endDownload(QStringLiteral("failed"), QStringLiteral("that site does not support carrying on a download.") + stoppedHint); return; }
            QFile f(self->m_dlPart);
            if (!f.open(self->m_dlHave > 0 ? QIODevice::WriteOnly | QIODevice::Append : QIODevice::WriteOnly | QIODevice::Truncate) || f.write(r.body) != r.body.size()) {
                self->endDownload(QStringLiteral("failed"), QStringLiteral("could not write the model file (is there room on the disk?)")); return; }
            f.close();
            self->m_dlHave += r.body.size();
            if (r.total > 0) self->m_dlTotal = r.total;
            else if (r.status == 200) self->m_dlTotal = self->m_dlHave;      // the whole file came at once
            self->m_download.insert(QStringLiteral("downloaded"), self->m_dlHave);
            if (self->m_dlTotal > 0) self->m_download.insert(QStringLiteral("total"), self->m_dlTotal);
            emit self->downloadChanged();
        }
        const bool done = end416 || r.body.isEmpty() || (self->m_dlTotal > 0 && self->m_dlHave >= self->m_dlTotal) || (self->m_dlTotal <= 0 && r.body.size() < kSlice);
        if (!done) { QTimer::singleShot(0, self, [self, run] { if (self && run == self->m_dlRun) self->nextSlice(); }); return; }
        // finished: checked against the list's size and checksum when it has them, then kept
        const NotesyModels::Preset *p = NotesyModels::presetById(self->m_dlPreset);
        bool discard = false;
        const QString problem = p ? NotesyModels::verify(self->m_dlPart, p->bytes, p->sha1, &discard) : QString();
        if (!problem.isEmpty()) { if (discard) QFile::remove(self->m_dlPart); self->endDownload(QStringLiteral("failed"), problem); return; }
        const QString final = self->m_dlPart.chopped(5);
        if (!QFile::rename(self->m_dlPart, final)) { self->endDownload(QStringLiteral("failed"), QStringLiteral("could not keep the downloaded model")); return; }
        self->endDownload(QStringLiteral("done"), {});
    }, l);
}

void Notesy::endDownload(const QString &state, const QString &error)
{
    m_download.insert(QStringLiteral("state"), state);
    m_download.insert(QStringLiteral("error"), error);
    if (state == QLatin1String("done")) m_download.insert(QStringLiteral("downloaded"), m_download.value(QStringLiteral("total")));
    if (m_net) m_net->close(QStringLiteral("ai"));
    DiagLog::note(state == QLatin1String("done") ? QStringLiteral("notesy: a model download finished") : QStringLiteral("notesy: a model download stopped"));
    emit downloadChanged(); emit changed();
}

void Notesy::cancelDownload()
{
    if (m_download.value(QStringLiteral("state")).toString() != QLatin1String("running")) return;
    ++m_dlRun;
    endDownload(QStringLiteral("failed"), QStringLiteral("stopped. Press download again to carry on from where it got to."));
}

} // namespace hop
