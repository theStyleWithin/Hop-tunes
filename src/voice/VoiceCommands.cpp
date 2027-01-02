// SPDX-License-Identifier: LicenseRef-REE-2.0
#include "voice/VoiceCommands.h"

#include <QHash>
#include <algorithm>
#include <QRegularExpression>
#include <QSet>
#include <QStringList>

namespace hop {
namespace VoiceCommands {

namespace {

const QHash<QString, int> &numberWords()
{
    static const QHash<QString, int> n = {{"zero", 0}, {"one", 1}, {"two", 2}, {"three", 3}, {"four", 4}, {"five", 5}, {"six", 6}, {"seven", 7}, {"eight", 8},
        {"nine", 9}, {"ten", 10}, {"eleven", 11}, {"twelve", 12}, {"twenty", 20}, {"once", 1}, {"twice", 2}, {"thrice", 3}};
    return n;
}

VoiceIntent fail(const QString &said, const QString &why, bool wake = true)
{
    VoiceIntent v; v.said = said; v.reply = why; v.heardWake = wake; return v;
}

VoiceIntent go(const QString &said, const QString &view, const QString &tab, const QString &category, const QString &label)
{
    VoiceIntent v; v.ok = true; v.heardWake = true; v.said = said; v.action = QStringLiteral("goto");
    if (tab == QLatin1String("music")) v.args = {{"view", view}, {"tab", tab}, {"category", QString()}, {"sub", category}};   // music: artists | albums | songs | playlists
    else v.args = {{"view", view}, {"tab", tab}, {"category", category}};
    v.reply = QStringLiteral("going to ") + label;
    return v;
}

struct Place { const char *words; const char *view, *tab, *category, *label; };
const Place kPlaces[] = {
    {"movies|movie|films|film|cinema|the movies", "collection", "videos", "movies", "movies"},
    {"shows|tv shows|tv show|tv|series|television", "collection", "videos", "shows", "shows"},
    {"cartoons|cartoon|western animation|western animations|western cartoons|western cartoon", "collection", "videos", "cartoons", "cartoons"},
    {"anime|animes|any may|japanese cartoons|japanese cartoon|japanese animation|japanese animations", "collection", "videos", "anime", "anime"},
    {"videos|video", "collection", "videos", "movies", "videos"},   // no sub-category said: the default one, movies
    {"artists|artist", "collection", "music", "artists", "artists"},
    {"albums|album", "collection", "music", "albums", "albums"},
    {"songs|song|all songs|tracks", "collection", "music", "songs", "songs"},
    {"playlists|playlist", "collection", "music", "playlists", "playlists"},
    {"music|my music|library|collection|tunes", "collection", "music", "", "music"},
    {"games|game|game shelf|my games|gaming", "collection", "games", "", "games"},
    {"pictures|picture|photos|photo|images|image", "collection", "pictures", "", "pictures"},
    {"audiobooks|audiobook|audio books|audio book", "collection", "audiobooks", "", "audiobooks"},
    {"books|book|ebooks|ebook|e books|e book", "collection", "ebooks", "", "books"},
    {"podcasts|podcast", "collection", "podcasts", "", "podcasts"},
    {"apps|app|applications|application", "collection", "apps", "", "apps"},
    {"notesy|ai|the ai", "collection", "ai", "", "notesy"},
    {"now playing|whats playing|the player", "now playing", "", "", "now playing"},
    {"quickplay|quick play", "quickplay", "", "", "quickplay"},
    {"settings|options|preferences", "settings", "", "", "settings"},
};

bool placeFor(const QString &name, VoiceIntent *out, const QString &said)
{
    QString n = name;
    n.remove(QRegularExpression(QStringLiteral("^(the|my|a|some)\\s+")));
    const QString withThe = name;
    for (const Place &p : kPlaces) {
        const QStringList ws = QString::fromLatin1(p.words).split(QLatin1Char('|'));
        if (ws.contains(n) || ws.contains(withThe)) {
            *out = go(said, QString::fromLatin1(p.view), QString::fromLatin1(p.tab), QString::fromLatin1(p.category), QString::fromLatin1(p.label));
            return true;
        }
    }
    return false;
}

// one letter wrong, missing or extra ("podcat", "musik"): only for longer words, so short words are never guessed at
bool nearWord(const QString &a, const QString &b)
{
    if (a == b) return true;
    if (a.size() < 5 || b.size() < 5 || qAbs(a.size() - b.size()) > 1) return false;
    int i = 0;
    while (i < a.size() && i < b.size() && a.at(i) == b.at(i)) ++i;
    if (a.size() == b.size()) return a.mid(i + 1) == b.mid(i + 1) || (i + 1 < a.size() && a.at(i) == b.at(i + 1) && a.at(i + 1) == b.at(i) && a.mid(i + 2) == b.mid(i + 2));
    const QString &longer = a.size() > b.size() ? a : b, &shorter = a.size() > b.size() ? b : a;
    return longer.mid(i + 1) == shorter.mid(i);
}

// Find the place the person means anywhere in what was heard (the speech engine often drops or garbles the small words around it:
// "take [unk] movies", "go shows", "take me two the cartoons"). The longest name wins, a later one beats an earlier one of the same length.
// How many letters apart two words are (insert, delete, change); small numbers mean "sounds like it".
int letterDistance(const QString &a, const QString &b)
{
    QVector<int> prev(b.size() + 1), cur(b.size() + 1);
    for (int j = 0; j <= b.size(); ++j) prev[j] = j;
    for (int i = 1; i <= a.size(); ++i) {
        cur[0] = i;
        for (int j = 1; j <= b.size(); ++j) cur[j] = qMin(qMin(prev[j] + 1, cur[j - 1] + 1), prev[j - 1] + (a.at(i - 1) == b.at(j - 1) ? 0 : 1));
        std::swap(prev, cur);
    }
    return prev[b.size()];
}

// A word that is close to a place name, but not close enough to act on: the person is asked "did you mean ...?" instead.
// Only long words (a short word is too easily another word), at most two letters off, and never one of the command words themselves.
const Place *closePlace(const QStringList &toks, const QSet<QString> &ignore, QString *misheard, QString *meant)
{
    const Place *best = nullptr;
    int bestD = 3;
    for (const QString &t : toks) {
        if (t.size() < 5 || ignore.contains(t)) continue;
        for (const Place &p : kPlaces)
            for (const QString &phrase : QString::fromLatin1(p.words).split(QLatin1Char('|'))) {
                if (phrase.contains(QLatin1Char(' ')) || phrase.size() < 5) continue;
                const int d = letterDistance(t, phrase);
                if (d > 0 && d < bestD) { bestD = d; best = &p; if (misheard) *misheard = t; if (meant) *meant = phrase; }
            }
    }
    return best;
}

const Place *findPlace(const QStringList &toks, bool fuzzy, int *at = nullptr, int *len = nullptr)
{
    const Place *best = nullptr;
    int bestLen = 0, bestAt = -1;
    for (const Place &p : kPlaces) {
        for (const QString &phrase : QString::fromLatin1(p.words).split(QLatin1Char('|'))) {
            const QStringList pw = phrase.split(QLatin1Char(' '), Qt::SkipEmptyParts);
            for (int i = 0; i + pw.size() <= toks.size(); ++i) {
                bool all = true;
                for (int k = 0; k < pw.size() && all; ++k) all = toks.at(i + k) == pw.at(k) || (fuzzy && pw.size() == 1 && nearWord(toks.at(i + k), pw.at(k)));
                if (!all) continue;
                if (pw.size() > bestLen || (pw.size() == bestLen && i > bestAt)) { best = &p; bestLen = int(pw.size()); bestAt = i; }
            }
        }
    }
    if (at) *at = bestAt;
    if (len) *len = bestLen;
    return best;
}

} // namespace

QString normalise(const QString &heard)
{
    QString s = heard.toLower();
    s.replace(QRegularExpression(QStringLiteral("(?<=\\s|^)x\\s*(\\d+)")), QStringLiteral("\\1 times"));    // "x2" -> "2 times"
    s.replace(QRegularExpression(QStringLiteral("(?<=\\s|^)(\\d+)\\s*x(?=\\s|$)")), QStringLiteral("\\1 times"));    // "2x" -> "2 times"
    s.replace(QRegularExpression(QStringLiteral("[^a-z0-9\\s']")), QStringLiteral(" "));
    s.remove(QLatin1Char('\''));
    QStringList out;
    for (const QString &w : s.split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts))
        out << (numberWords().contains(w) ? QString::number(numberWords().value(w)) : w);
    return out.join(QLatin1Char(' '));
}

VoiceIntent parse(const QString &heard, const QString &wakeWord, bool needWake)
{
    QString s = normalise(heard);
    const QString wake = normalise(wakeWord).isEmpty() ? QStringLiteral("computer") : normalise(wakeWord);
    bool wakeSeen = false;
    s.remove(QRegularExpression(QStringLiteral("(?<=\\s|^)unk(?=\\s|$)")));
    s = s.simplified();
    s.remove(QRegularExpression(QStringLiteral("^(hey|ok|okay)\\s+")));
    if (s == wake) { VoiceIntent v; v.heardWake = true; v.said = QString(); v.reply = QStringLiteral("yes?"); return v; }
    if (s.startsWith(wake + QLatin1Char(' '))) { s = s.mid(wake.size() + 1); wakeSeen = true; }
    if (!wakeSeen && needWake) return {};                                  // not meant for us: said nothing, did nothing
    s.remove(QRegularExpression(QStringLiteral("^(please|hey|ok|okay)\\s+")));
    s.remove(QRegularExpression(QStringLiteral("\\s+please$")));
    s.remove(QRegularExpression(QStringLiteral("(?<=\\s|^)unk(?=\\s|$)")));                 // "[unk]" = a word the engine could not make out: ignored
    s = s.simplified();
    const QString said = s;
    if (s.isEmpty()) return fail(said, QStringLiteral("yes?"));

    VoiceIntent v;
    static const QRegularExpression goRe(QStringLiteral("^(?:take me|go|open|show me|show|switch|bring up|navigate)(?:\\s+(?:to|2))?\\s+(.+)$"));
    static const QRegularExpression scrollRe(QStringLiteral("^(?:scroll|page)\\s+(down|up)(?:\\s+(\\d+)(?:\\s+times?)?)?$"));
    static const QRegularExpression scrollEdge(QStringLiteral("^scroll\\s+(?:all the way\\s+)?(?:(?:to|2)\\s+)?(?:the\\s+)?(top|bottom|end|start)$"));
    static const QRegularExpression scrollTimes(QStringLiteral("^scroll\\s+(down|up)\\s+(?:by\\s+)?(\\d+)\\s*(?:times?|pages?)?$"));
    static const QRegularExpression searchRe(QStringLiteral("^(?:search|look)\\s+(?:(?:for|4|up)\\s+)?(.+)$"));
    static const QRegularExpression launchRe(QStringLiteral("^(?:launch|start|run)\\s+(.+)$"));

    // moving about: up, down, left, right ("scroll down 2 times", "move up", "go down"), and the ends ("top", "go all the way to the bottom")
    static const QRegularExpression moveRe(QStringLiteral("^(?:(?:scroll|move|go|page|head|jump)\\s+)?(up|down|left|right)(?:\\s+(?:by\\s+)?(\\d+)(?:\\s+(?:times?|pages?))?)?$"));
    static const QRegularExpression allTheWayRe(QStringLiteral("^(?:scroll|move|go|jump|head)\\s+all the way\\s+(up|down)$"));
    static const QRegularExpression bareEdgeRe(QStringLiteral("^(?:the\\s+)?(top|bottom)$"));
    static const QRegularExpression verbEdgeRe(QStringLiteral("^(?:scroll|move|go|take me|jump|head)\\s+(?:all the way\\s+)?(?:(?:to|2)\\s+)?(?:the\\s+)?(top|bottom|end|start)$"));
    QRegularExpressionMatch m;
    auto edge = [&](const QString &e0) {
        const QString e = e0 == QLatin1String("end") ? QStringLiteral("bottom") : e0 == QLatin1String("start") ? QStringLiteral("top") : e0;
        VoiceIntent r; r.ok = true; r.heardWake = true; r.said = said; r.action = QStringLiteral("scroll"); r.args = {{"edge", e}};
        r.reply = QStringLiteral("going to the ") + e;
        return r;
    };
    if ((m = bareEdgeRe.match(s)).hasMatch() || (m = verbEdgeRe.match(s)).hasMatch()) return edge(m.captured(1));
    if ((m = allTheWayRe.match(s)).hasMatch()) return edge(m.captured(1) == QLatin1String("up") ? QStringLiteral("top") : QStringLiteral("bottom"));
    if ((m = moveRe.match(s)).hasMatch()) {
        const int times = m.captured(2).isEmpty() ? 1 : qBound(1, m.captured(2).toInt(), 20);
        v.ok = true; v.heardWake = true; v.said = said; v.action = QStringLiteral("scroll");
        v.args = {{"dir", m.captured(1)}, {"times", times}};
        v.reply = QStringLiteral("going ") + m.captured(1) + (times > 1 ? QStringLiteral(" x%1").arg(times) : QString());
        return v;
    }
    if ((m = scrollEdge.match(s)).hasMatch()) {
        const QString e = m.captured(1) == QLatin1String("end") ? QStringLiteral("bottom") : m.captured(1) == QLatin1String("start") ? QStringLiteral("top") : m.captured(1);
        v.ok = true; v.heardWake = true; v.said = said; v.action = QStringLiteral("scroll"); v.args = {{"edge", e}};
        v.reply = QStringLiteral("scrolling to the ") + e;
        return v;
    }
    if ((m = scrollRe.match(s)).hasMatch()) {
        const int times = m.captured(2).isEmpty() ? 1 : qBound(1, m.captured(2).toInt(), 20);
        v.ok = true; v.heardWake = true; v.said = said; v.action = QStringLiteral("scroll");
        v.args = {{"dir", m.captured(1)}, {"times", times}};
        v.reply = QStringLiteral("scrolling ") + m.captured(1) + (times > 1 ? QStringLiteral(" x%1").arg(times) : QString());
        return v;
    }
    if ((m = searchRe.match(s)).hasMatch()) {                                // the search words are kept as said (lower case), minus the lead-in
        v.ok = true; v.heardWake = true; v.said = said; v.action = QStringLiteral("search"); v.args = {{"term", m.captured(1).trimmed()}};
        v.reply = QStringLiteral("searching for ") + m.captured(1).trimmed();
        return v;
    }
    if ((m = launchRe.match(s)).hasMatch()) {
        v.ok = true; v.heardWake = true; v.said = said; v.action = QStringLiteral("launch"); v.args = {{"app", m.captured(1).trimmed()}};
        v.reply = QStringLiteral("launching ") + m.captured(1).trimmed();
        return v;
    }
    static const QHash<QString, QString> playback = {{"pause", "pause"}, {"stop", "pause"}, {"play", "play"}, {"resume", "play"}, {"continue", "play"}, {"next", "next"}, {"skip", "next"},
        {"next song", "next"}, {"skip this song", "next"}, {"previous", "previous"}, {"previous song", "previous"}, {"go back", "previous"}, {"louder", "louder"},
        {"volume up", "louder"}, {"quieter", "quieter"}, {"volume down", "quieter"}, {"mute", "mute"}};
    if (playback.contains(s)) {
        v.ok = true; v.heardWake = true; v.said = said; v.action = QStringLiteral("playback"); v.args = {{"what", playback.value(s)}};
        v.reply = playback.value(s);
        return v;
    }
    auto make = [&](const QString &action, const QVariantMap &args, const QString &reply) {
        VoiceIntent r; r.ok = true; r.heardWake = true; r.said = said; r.action = action; r.args = args; r.reply = reply; return r;
    };
    // answering a question the computer asked ("start it?"): only with the wake word, like everything else
    if (s == QLatin1String("remember that") || s == QLatin1String("remember it") || s == QLatin1String("learn that") || s == QLatin1String("remember this"))
        return make(QStringLiteral("remember"), {}, QStringLiteral("remembering that"));
    if (s == QLatin1String("yes") || s == QLatin1String("yes please") || s == QLatin1String("confirm") || s == QLatin1String("go ahead") || s == QLatin1String("do it")
        || s == QLatin1String("start it") || s == QLatin1String("launch it") || s == QLatin1String("yes start it"))
        return make(QStringLiteral("confirm"), {}, QStringLiteral("ok"));
    if (s == QLatin1String("no") || s == QLatin1String("nope") || s == QLatin1String("no thanks")) return make(QStringLiteral("stop"), {}, QStringLiteral("ok"));
    // next and previous chapter, page, episode, picture ("turn the page")
    static const QRegularExpression stepRe(QStringLiteral("^(?:go to\\s+)?(?:the\\s+)?(next|previous|last|back)\\s+(chapter|page|episode|picture|photo|image)$"));
    if ((m = stepRe.match(s)).hasMatch()) {
        const QString unit = (m.captured(2) == QLatin1String("photo") || m.captured(2) == QLatin1String("image")) ? QStringLiteral("picture") : m.captured(2);
        const QString dir = m.captured(1) == QLatin1String("next") ? QStringLiteral("next") : QStringLiteral("previous");
        return make(QStringLiteral("step"), {{"unit", unit}, {"dir", dir}}, (dir == QLatin1String("next") ? QStringLiteral("next ") : QStringLiteral("previous ")) + unit);
    }
    if (s == QLatin1String("turn the page") || s == QLatin1String("turn page") || s == QLatin1String("flip the page"))
        return make(QStringLiteral("step"), {{"unit", "page"}, {"dir", "next"}}, QStringLiteral("next page"));
    // skipping through what plays: "skip forward 30 seconds", "rewind", "back 10 seconds" ("go back" and "skip" alone keep their meaning: the previous and next song)
    {
        static const QRegularExpression skipRe(QStringLiteral("^(skip|jump|go|fast forward|forward|rewind|back|backward)(?:\\s+(forward|ahead|back|backward))?(?:\\s+(?:by\\s+)?(\\d+)(?:\\s+(seconds?|minutes?|mins?))?)?$"));
        if ((m = skipRe.match(s)).hasMatch()) {
            const QString w = m.captured(1), d = m.captured(2);
            const bool fwdWord = w == QLatin1String("fast forward") || w == QLatin1String("forward"), backWord = w == QLatin1String("rewind") || w == QLatin1String("back") || w == QLatin1String("backward");
            if (fwdWord || backWord || !d.isEmpty()) {
                const bool back = backWord || d == QLatin1String("back") || d == QLatin1String("backward");
                int secs = m.captured(3).isEmpty() ? (back ? 10 : 30) : qBound(1, m.captured(3).toInt(), 3600);
                if (m.captured(4).startsWith(QLatin1String("min"))) secs = qBound(1, secs * 60, 3600);
                return make(QStringLiteral("skip"), {{"seconds", back ? -secs : secs}}, (back ? QStringLiteral("back ") : QStringLiteral("forward ")) + QString::number(secs) + QStringLiteral(" seconds"));
            }
        }
    }
    static const QRegularExpression closeRe(QStringLiteral("^close(?:\\s+(?:the|this|it))?(?:\\s+(book|picture|photo|image|video|movie|player))?$"));
    if ((m = closeRe.match(s)).hasMatch()) return make(QStringLiteral("close"), {{"what", m.captured(1)}}, QStringLiteral("closing"));
    // picking up where you left off
    static const QRegularExpression resumeRe(QStringLiteral("^(?:continue|resume|keep)\\s+(?:my\\s+|the\\s+)?(listening|reading|audiobook|book|podcast|episode)$"));
    if ((m = resumeRe.match(s)).hasMatch()) {
        const QString w = m.captured(1);
        const QString kind = (w == QLatin1String("reading") || w == QLatin1String("book")) ? QStringLiteral("read") : QStringLiteral("listen");
        return make(QStringLiteral("resume"), {{"kind", kind}}, kind == QLatin1String("read") ? QStringLiteral("continuing your book") : QStringLiteral("continuing where you left off"));
    }
    // "read dune": a book from the person's own files
    static const QRegularExpression readRe(QStringLiteral("^(?:read|open the book|open book)\\s+(.+)$"));
    if ((m = readRe.match(s)).hasMatch())
        return make(QStringLiteral("read"), {{"query", m.captured(1).trimmed()}}, QStringLiteral("looking for the book ") + m.captured(1).trimmed());
    static const QRegularExpression playRe(QStringLiteral("^(?:play|put on|watch|listen to|start playing)\\s+(.+)$"));
    if ((m = playRe.match(s)).hasMatch()) {
        const QString what = m.captured(1).trimmed();
        if (placeFor(what, &v, said)) return v;                              // "play music", "play movies": nothing in particular was named, so just that place
        v.ok = true; v.heardWake = true; v.said = said; v.action = QStringLiteral("playmedia"); v.args = {{"query", what}};   // "play star wars episode 1", "play linkin park"
        v.reply = QStringLiteral("looking for ") + what;
        return v;
    }
    {
        static const QSet<QString> verbs = {"take", "go", "goto", "open", "show", "switch", "bring", "navigate", "head", "jump", "visit"};
        static const QSet<QString> filler = {"the", "a", "my", "to", "2", "too", "two", "me", "up", "section", "tab", "screen", "menu", "page", "please", "some", "of", "in"};
        const QStringList toks = s.split(QLatin1Char(' '), Qt::SkipEmptyParts);
        bool verb = false;
        for (const QString &t : toks) if (verbs.contains(t)) verb = true;
        // with a word for going ("take me to the movies", "go shows") the place can be anywhere in what was heard; without one it must be
        // the only thing said ("the movies", "computer shows"), so "pause music" or "play the music" are never taken for a trip to the music tab
        int at = -1, len = 0;
        if (const Place *p = findPlace(toks, true, &at, &len)) {
            bool alone = true;
            for (int i = 0; i < toks.size(); ++i) if ((i < at || i >= at + len) && !filler.contains(toks.at(i))) alone = false;
            if (verb || alone) {
                // "open the holiday album", "show me dune": more than just the place was said, so look for a thing of that name first (the app goes to the
                // place if nothing in the person's files has that name)
                QStringList extra;
                for (int i = 0; i < toks.size(); ++i) if ((i < at || i >= at + len) && !verbs.contains(toks.at(i)) && !filler.contains(toks.at(i))) extra << toks.at(i);
                if ((toks.contains(QLatin1String("open")) || toks.contains(QLatin1String("show"))) && !extra.isEmpty()) {
                    QStringList what;
                    for (const QString &t : toks) if (!verbs.contains(t) && !filler.contains(t)) what << t;
                    VoiceIntent r = go(said, QString::fromLatin1(p->view), QString::fromLatin1(p->tab), QString::fromLatin1(p->category), QString::fromLatin1(p->label));
                    r.action = QStringLiteral("openitem");
                    r.args.insert(QStringLiteral("query"), what.join(QLatin1Char(' ')));
                    r.args.insert(QStringLiteral("fallback"), true);
                    r.reply = QStringLiteral("looking for ") + what.join(QLatin1Char(' '));
                    return r;
                }
                return go(said, QString::fromLatin1(p->view), QString::fromLatin1(p->tab), QString::fromLatin1(p->category), QString::fromLatin1(p->label));
            }
        }
        // "animation" alone is the one word the speech engine hears for "anime" and for cartoons alike: ask, and say how to get the other one
        if (toks.contains(QLatin1String("animation")) || toks.contains(QLatin1String("animations"))) {
            VoiceIntent r; r.ok = true; r.heardWake = true; r.said = said; r.action = QStringLiteral("suggest");
            r.suggest = QStringLiteral("take me to the anime");
            r.args = {{"from", QStringLiteral("animation")}, {"to", QStringLiteral("anime")}, {"label", QStringLiteral("anime")}};
            r.reply = QStringLiteral("did you mean anime? say yes. for cartoons, say western animation");
            return r;
        }
        // nothing matched, but one word is close to a place ("animay" for "anime"): ask first, never act on a guess
        if (!(toks.contains(QLatin1String("open")) || toks.contains(QLatin1String("show")))) {
            QString heardWord, meantWord;
            QSet<QString> skip = verbs; for (const QString &f : filler) skip.insert(f);
            QStringList rest; for (const QString &t : toks) if (!skip.contains(t)) rest << t;
            if ((verb || rest.size() == 1) && closePlace(rest, QSet<QString>(), &heardWord, &meantWord)) {
                const Place *cp = closePlace(rest, QSet<QString>(), nullptr, nullptr);
                VoiceIntent r; r.ok = true; r.heardWake = true; r.said = said; r.action = QStringLiteral("suggest");
                r.suggest = QStringLiteral("take me to the ") + meantWord;
                r.args = {{"from", heardWord}, {"to", meantWord}, {"label", QString::fromLatin1(cp->label)}};
                r.reply = QStringLiteral("did you mean ") + QString::fromLatin1(cp->label) + QStringLiteral("? say yes");
                return r;
            }
        }
        if (toks.contains(QLatin1String("open")) || toks.contains(QLatin1String("show"))) {   // "open dune", "show me the holiday album": a book, album, show or game of their own
            QStringList what;
            for (const QString &t : toks) if (!verbs.contains(t) && !filler.contains(t)) what << t;
            // one short word on its own ("open hey", "open end") is a misheard sound, not a title: say so instead of searching for it
            static const QSet<QString> garble = {"hey", "end", "and", "uh", "um", "ok", "okay", "yes", "no", "now", "one", "for", "four", "oh", "eh", "in", "on", "it"};
            const bool lone = what.size() == 1 && (what.first().size() < 4 || garble.contains(what.first()));
            if (!what.isEmpty() && !lone) return make(QStringLiteral("openitem"), {{"query", what.join(QLatin1Char(' '))}}, QStringLiteral("looking for ") + what.join(QLatin1Char(' ')));
        }
        if (verb && (m = goRe.match(s)).hasMatch())
            return fail(said, QStringLiteral("i do not know a place called ") + m.captured(1).trimmed());
        if (verb) return fail(said, QStringLiteral("where to? try \"take me to the movies\""));       // the words for going were heard, the place was not
    }
    if (s == QLatin1String("help") || s == QLatin1String("what can i say") || s == QLatin1String("what can you do")) {
        v.ok = true; v.heardWake = true; v.said = said; v.action = QStringLiteral("help"); v.reply = QStringLiteral("here is what you can say");
        return v;
    }
    if (s == QLatin1String("never mind") || s == QLatin1String("cancel") || s == QLatin1String("nevermind")) {
        v.ok = true; v.heardWake = true; v.said = said; v.action = QStringLiteral("stop"); v.reply = QStringLiteral("ok");
        return v;
    }
    return fail(said, QStringLiteral("sorry, i did not understand \"") + said + QStringLiteral("\""));
}

QStringList vocabulary(const QString &wake)
{
    QSet<QString> w;
    for (const char *x : {"take", "me", "to", "the", "go", "open", "show", "switch", "bring", "up", "navigate", "scroll", "page", "down", "times", "time", "all", "way", "top", "bottom",
                          "end", "start", "search", "for", "look", "launch", "run", "pause", "stop", "play", "resume", "continue", "next", "skip", "previous", "song", "this", "back",
                          "louder", "quieter", "volume", "mute", "help", "what", "can", "i", "say", "you", "do", "never", "mind", "cancel", "please", "hey", "ok", "okay", "a", "my",
                          "kick", "x", "by", "pages", "nevermind", "next", "previous", "last", "chapter", "page", "episode", "picture", "photo", "image", "turn", "flip", "skip", "forward", "ahead", "backward", "rewind", "fast", "seconds", "second", "minutes", "minute", "mins", "close", "book", "continue", "resume", "keep", "remember", "learn", "listening", "reading", "audiobook", "read", "yes", "confirm", "do", "it", "no", "nope", "thanks", "artists", "albums", "songs", "playlists", "watch", "listen", "put", "on", "playing", "episode", "season", "part", "ep", "by", "left", "right", "move", "head", "jump", "visit", "goto", "section", "tab", "screen", "menu", "some", "of", "in"})
        w.insert(QString::fromLatin1(x));
    for (auto it = numberWords().cbegin(); it != numberWords().cend(); ++it) w.insert(it.key());
    for (const Place &p : kPlaces)
        for (const QString &phrase : QString::fromLatin1(p.words).split(QLatin1Char('|')))
            for (const QString &x : phrase.split(QLatin1Char(' '), Qt::SkipEmptyParts)) w.insert(x);
    for (const QString &x : normalise(wake).split(QLatin1Char(' '), Qt::SkipEmptyParts)) w.insert(x);
    QStringList out = w.values();
    out.sort();
    return out;
}

QStringList examples(const QString &wake)
{
    const QString w = wake.isEmpty() ? QStringLiteral("computer") : wake;
    return {w + QStringLiteral(", take me to the movies"), w + QStringLiteral(", open settings"), w + QStringLiteral(", scroll down two times"),
            w + QStringLiteral(", scroll to the bottom"), w + QStringLiteral(", search for star wars"), w + QStringLiteral(", launch kick"),
            w + QStringLiteral(", pause"), w + QStringLiteral(", next song"), w + QStringLiteral(", what can I say")};
}

QString resolveWake(const QString &text, const QString &wake)
{
    QString t = text;
    t.replace(QStringLiteral("{wake}"), wake.isEmpty() ? QStringLiteral("computer") : wake, Qt::CaseInsensitive);
    return t;
}

QString targetWake(const QString &text, const QString &wake)
{
    const QString w = normalise(wake);
    if (w.isEmpty()) return text;
    // whole words only, so a wake word inside another word is left alone
    QStringList out;
    const QStringList toks = normalise(text).split(QLatin1Char(' '), Qt::SkipEmptyParts), ww = w.split(QLatin1Char(' '), Qt::SkipEmptyParts);
    for (int i = 0; i < toks.size();) {
        if (toks.mid(i, ww.size()) == ww) { out << QStringLiteral("{wake}"); i += ww.size(); }
        else out << toks.at(i++);
    }
    return out.join(QLatin1Char(' '));
}

QString checkWake(const QString &word)
{
    const QStringList toks = normalise(word).split(QLatin1Char(' '), Qt::SkipEmptyParts);
    if (toks.isEmpty()) return {};
    // the names of screens are fine (the wake word "notesy" is also the AI tab: "notesy take me to notesy" is clear); the words that start commands are not
    QSet<QString> screens;
    for (const Place &p : kPlaces)
        for (const QString &phrase : QString::fromLatin1(p.words).split(QLatin1Char('|')))
            if (!phrase.contains(QLatin1Char(' '))) screens.insert(phrase);       // (the words inside "quick play" or "now playing" are not screen names on their own)
    const QStringList base = vocabulary(QString());
    for (const QString &t : toks)
        if (base.contains(t) && !screens.contains(t)) return QStringLiteral("\"") + t + QStringLiteral("\" is one of the words her commands use, so every command would be ambiguous. pick a word that is not a command word, like computer");
    return {};
}

QString applyAliases(const QString &heard, const QList<Alias> &aliases, const QString &wake)
{
    if (aliases.isEmpty()) return heard;
    QStringList toks = normalise(heard).split(QLatin1Char(' '), Qt::SkipEmptyParts);
    QList<Alias> sorted;
    for (const Alias &a : aliases) {
        const Alias r{resolveWake(a.from, wake), resolveWake(a.to, wake), a.group};
        if (!normalise(r.from).isEmpty() && !normalise(r.to).isEmpty()) sorted.append(r);
    }
    std::sort(sorted.begin(), sorted.end(), [](const Alias &a, const Alias &b) { return normalise(a.from).split(' ').size() > normalise(b.from).split(' ').size(); });   // longer wording first
    for (const Alias &a : std::as_const(sorted)) {
        const QStringList from = normalise(a.from).split(QLatin1Char(' '), Qt::SkipEmptyParts), to = normalise(a.to).split(QLatin1Char(' '), Qt::SkipEmptyParts);
        for (int i = 0; i + from.size() <= toks.size();) {
            if (toks.mid(i, from.size()) == from) { for (int k = 0; k < from.size(); ++k) toks.removeAt(i); for (int k = 0; k < to.size(); ++k) toks.insert(i + k, to.at(k)); i += to.size(); }
            else ++i;
        }
    }
    return toks.join(QLatin1Char(' '));
}

QString checkAlias(const QString &from, const QString &to, const QString &wake)
{
    const QString f = normalise(resolveWake(from, wake)), t = normalise(resolveWake(to, wake));
    if (f.isEmpty() || t.isEmpty()) return QStringLiteral("both boxes need words");
    if (f.size() > 40 || t.size() > 60) return QStringLiteral("that is too long: a few words is enough");
    if (f == t) return QStringLiteral("those are the same words");
    if (f.split(QLatin1Char(' ')).size() > 5) return QStringLiteral("use five words or fewer for what she hears");
    // a whole command must really be one she understands (a single word may be a name: a show, an album, a game)
    if (t.contains(QLatin1Char(' ')) && !parse(wake + QLatin1Char(' ') + t, wake, true).ok)
        return QStringLiteral("she does not understand \"") + t + QStringLiteral("\" as a command, so a custom phrase cannot point at it. see the list for the ones she knows");
    return {};
}

QStringList vocabularyWith(const QString &wake, const QList<Alias> &aliases)
{
    QSet<QString> w;
    for (const QString &x : vocabulary(wake)) w.insert(x);
    for (const Alias &a : aliases) for (const QString &x : normalise(resolveWake(a.from, wake)).split(QLatin1Char(' '), Qt::SkipEmptyParts)) w.insert(x);
    QStringList out(w.cbegin(), w.cend());
    out.sort();
    return out;
}

QString pickHeard(const QString &top, const QStringList &alternatives, const QString &wake)
{
    auto isCommand = [&](const VoiceIntent &v) { return v.ok && v.action != QLatin1String("suggest") && !v.action.isEmpty(); };
    if (isCommand(parse(top, wake, true))) return top;
    QString chosen; VoiceIntent first; int agreeing = 0; bool disagree = false;
    for (const QString &a : alternatives) {
        const VoiceIntent v = parse(a, wake, true);
        if (!isCommand(v)) continue;
        if (agreeing == 0) { first = v; chosen = a; }
        else if (v.action != first.action || v.args != first.args) disagree = true;
        ++agreeing;
    }
    return (agreeing > 0 && !disagree) ? chosen : top;
}

QVariantList catalog(const QString &wake)
{
    const QString w = (wake.isEmpty() ? QStringLiteral("computer") : wake) + QStringLiteral(", ");
    struct Item { const char *say, *example, *does; };
    struct Group { const char *title; QList<Item> items; };
    const QList<Group> groups = {
        {"getting her attention", {
            {"<wake word>", "", "she answers \"yes?\" and listens for one command"},
            {"what can I say", "what can I say", "shows a few commands that fit the screen you are on"}}},
        {"moving around", {
            {"up / down / left / right", "down", "scrolls that way"},
            {"scroll down 2 times", "scroll down two times", "scrolls that many pages"},
            {"scroll to the top / bottom", "scroll to the bottom", "jumps to one end"},
            {"go all the way down", "go all the way down", "jumps to the end"}}},
        {"going to a screen", {
            {"take me to the movies", "take me to the movies", "videos > movies (\"videos\" on its own means movies)"},
            {"shows / cartoons / anime", "take me to the shows", "the other video sections (also \"western animation\" for cartoons and \"japanese cartoons\" for anime)"},
            {"take me to music", "take me to music", "the music tab"},
            {"artists / albums / songs / playlists", "show me my albums", "that part of the music tab"},
            {"games / pictures / audiobooks / ebooks / podcasts / apps", "go to games", "that tab"},
            {"open settings", "open settings", "settings"},
            {"go to now playing", "go to now playing", "the now playing screen"}}},
        {"searching", {
            {"search for <words>", "search for star wars", "types only the words into the search box on this screen"}}},
        {"music", {
            {"play <song, artist or album>", "play neon rain", "starts it from your own files: an artist from the first song of the first album"},
            {"play music", "play music", "opens the music tab"},
            {"pause / play / stop", "pause", "controls what is playing"},
            {"next song / previous song", "next song", "skips"},
            {"louder / quieter / mute", "louder", "volume"},
            {"skip forward 30 seconds", "skip forward 30 seconds", "jumps ahead (or \"skip back 30 seconds\")"}}},
        {"videos", {
            {"play <title>", "play star wars episode 1", "starts it where you left off"},
            {"play <show> episode <n>", "play star wars episode 2", "that episode (also \"season 1 episode 3\")"}}},
        {"podcasts and audiobooks", {
            {"play <show>", "play night radio", "the episode you left unfinished, else the newest saved one"},
            {"listen to <title>", "listen to moby dick", "starts the audiobook where you left off"},
            {"continue listening", "continue listening", "picks up what you were listening to"},
            {"next / previous episode or chapter", "next chapter", "moves within the show or book"}}},
        {"books", {
            {"read <title>", "read dune", "opens the book where you left off"},
            {"continue reading", "continue reading", "opens the book you were reading"},
            {"next page / previous page", "next page", "turns the page"},
            {"next chapter / previous chapter", "next chapter", "moves a chapter"},
            {"close the book", "close the book", "closes it and remembers the place"}}},
        {"pictures", {
            {"open <album>", "open the holiday album", "opens that picture album"},
            {"next picture / previous picture", "next picture", "moves through the album"},
            {"close the picture", "close the picture", "closes the viewer"}}},
        {"games", {
            {"open <game>", "open hades", "opens the game's page"},
            {"play <game>", "play hades", "she asks first; say \"yes\" within a few seconds to start it"},
            {"yes", "yes", "starts the game she asked about (nothing else)"}}},
        {"apps", {
            {"launch kick", "launch kick", "opens the app"}}},
    };
    QVariantList out;
    for (const Group &g : groups) {
        QVariantList items;
        for (const Item &i : g.items) {
            const QString ex = QString::fromUtf8(i.example);
            items.append(QVariantMap{{"say", QString::fromUtf8(i.say)}, {"example", ex.isEmpty() ? QString() : w + ex}, {"does", QString::fromUtf8(i.does)}});
        }
        out.append(QVariantMap{{"title", QString::fromUtf8(g.title)}, {"items", items}});
    }
    return out;
}

QStringList examplesFor(const QString &tab, const QString &wake)
{
    const QString w = (wake.isEmpty() ? QStringLiteral("computer") : wake) + QStringLiteral(", ");
    QStringList own;
    if (tab == QLatin1String("music")) own = {QStringLiteral("play linkin park"), QStringLiteral("play neon rain"), QStringLiteral("show me my albums"), QStringLiteral("next song"), QStringLiteral("skip forward 30 seconds")};
    else if (tab == QLatin1String("videos")) own = {QStringLiteral("play star wars episode 1"), QStringLiteral("take me to the shows"), QStringLiteral("scroll down two times"), QStringLiteral("pause")};
    else if (tab == QLatin1String("podcasts")) own = {QStringLiteral("play night radio"), QStringLiteral("continue listening"), QStringLiteral("next episode"), QStringLiteral("skip forward 30 seconds")};
    else if (tab == QLatin1String("audiobooks")) own = {QStringLiteral("listen to moby dick"), QStringLiteral("continue listening"), QStringLiteral("next chapter"), QStringLiteral("skip back 30 seconds")};
    else if (tab == QLatin1String("ebooks")) own = {QStringLiteral("read dune"), QStringLiteral("continue reading"), QStringLiteral("next page"), QStringLiteral("next chapter"), QStringLiteral("close the book")};
    else if (tab == QLatin1String("pictures")) own = {QStringLiteral("open the holiday album"), QStringLiteral("next picture"), QStringLiteral("previous picture"), QStringLiteral("close the picture")};
    else if (tab == QLatin1String("games")) own = {QStringLiteral("open hades"), QStringLiteral("play hades (she asks first: say yes)"), QStringLiteral("scroll right")};
    else if (tab == QLatin1String("apps")) own = {QStringLiteral("launch kick"), QStringLiteral("scroll down"), QStringLiteral("go to the top")};
    QStringList out;
    for (const QString &e : std::as_const(own)) out << w + e;
    out << w + QStringLiteral("take me to the movies") << w + QStringLiteral("open settings") << w + QStringLiteral("what can I say");
    return out;
}

} // namespace VoiceCommands
} // namespace hop
