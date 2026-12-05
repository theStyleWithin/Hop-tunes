// SPDX-License-Identifier: GPL-3.0-or-later
#include "voice/VoiceCommands.h"

#include <QHash>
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
    v.args = {{"view", view}, {"tab", tab}, {"category", category}};
    v.reply = QStringLiteral("going to ") + label;
    return v;
}

struct Place { const char *words; const char *view, *tab, *category, *label; };
const Place kPlaces[] = {
    {"movies|movie|films|film|cinema|the movies", "collection", "videos", "movies", "movies"},
    {"shows|tv shows|tv show|tv|series|television", "collection", "videos", "shows", "shows"},
    {"cartoons|cartoon|animation|animations", "collection", "videos", "cartoons", "cartoons"},
    {"anime|animes|any may", "collection", "videos", "anime", "anime"},
    {"videos|video", "collection", "videos", "movies", "videos"},   // no sub-category said: the default one, movies
    {"music|my music|songs|song|library|collection|tunes", "collection", "music", "", "music"},
    {"games|game|game shelf|my games|gaming", "collection", "games", "", "games"},
    {"pictures|picture|photos|photo|images|image", "collection", "pictures", "", "pictures"},
    {"audiobooks|audiobook|audio books|audio book", "collection", "audiobooks", "", "audiobooks"},
    {"books|book|ebooks|ebook|e books|e book|reading", "collection", "ebooks", "", "books"},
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
            if (verb || alone)
                return go(said, QString::fromLatin1(p->view), QString::fromLatin1(p->tab), QString::fromLatin1(p->category), QString::fromLatin1(p->label));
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
                          "kick", "x", "by", "pages", "nevermind", "watch", "listen", "put", "on", "playing", "episode", "season", "part", "ep", "by", "left", "right", "move", "head", "jump", "visit", "goto", "section", "tab", "screen", "menu", "some", "of", "in"})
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

} // namespace VoiceCommands
} // namespace hop
