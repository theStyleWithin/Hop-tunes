// SPDX-License-Identifier: LicenseRef-REE-2.0
#include "voice/MediaMatch.h"

#include <QHash>
#include <QRegularExpression>
#include <QSet>

namespace hop {
namespace MediaMatch {

namespace {

int roman(const QString &w)   // i..xx as a number, 0 if it is not one
{
    static const QHash<QString, int> r = {{"i", 1}, {"ii", 2}, {"iii", 3}, {"iv", 4}, {"v", 5}, {"vi", 6}, {"vii", 7}, {"viii", 8}, {"ix", 9}, {"x", 10},
        {"xi", 11}, {"xii", 12}, {"xiii", 13}, {"xiv", 14}, {"xv", 15}, {"xvi", 16}, {"xvii", 17}, {"xviii", 18}, {"xix", 19}, {"xx", 20}};
    return r.value(w, 0);
}

bool sameWord(const QString &a, const QString &b)
{
    if (a == b) return true;
    if (a.size() >= 3 && a + QLatin1Char('s') == b) return true;     // "movie" / "movies"
    if (b.size() >= 3 && b + QLatin1Char('s') == a) return true;
    return false;
}

} // namespace

QString fold(const QString &text)
{
    QString s = text.normalized(QString::NormalizationForm_D);
    QString out;
    for (const QChar c : std::as_const(s)) {
        if (c.category() == QChar::Mark_NonSpacing) continue;                    // the accents
        if (c == QLatin1Char('&')) out += QStringLiteral(" and ");
        else if (c == QLatin1Char('\'') || c == QChar(0x2019)) continue;
        else if (c.isLetterOrNumber()) out += c.toLower();
        else out += QLatin1Char(' ');
    }
    return out.simplified();
}

Query parseQuery(const QString &said)
{
    Query q;
    QString s = fold(said);
    {   // "episode one" -> "episode 1" (only after these words: "one direction" stays as it is)
        static const QHash<QString, int> nums = {{"zero", 0}, {"one", 1}, {"two", 2}, {"three", 3}, {"four", 4}, {"five", 5}, {"six", 6}, {"seven", 7}, {"eight", 8},
            {"nine", 9}, {"ten", 10}, {"eleven", 11}, {"twelve", 12}, {"thirteen", 13}, {"fourteen", 14}, {"fifteen", 15}, {"twenty", 20}};
        static const QRegularExpression markWord(QStringLiteral("\\b(episode|ep|part|season)\\s+([a-z]+)\\b"));
        QRegularExpressionMatchIterator it = markWord.globalMatch(s);
        QList<QRegularExpressionMatch> hits;
        while (it.hasNext()) hits << it.next();
        for (int i = int(hits.size()) - 1; i >= 0; --i) {
            const auto &h = hits.at(i);
            if (nums.contains(h.captured(2))) s.replace(h.capturedStart(2), h.capturedLength(2), QString::number(nums.value(h.captured(2))));
        }
    }
    static const QRegularExpression sxe(QStringLiteral("\\bs\\s*(\\d{1,2})\\s*e\\s*(\\d{1,3})\\b"));
    static const QRegularExpression season(QStringLiteral("\\bseason\\s+(\\d{1,2})\\b"));
    static const QRegularExpression episode(QStringLiteral("\\b(?:episode|ep|part)\\s+(\\d{1,3}|[ivx]{1,5})\\b"));
    QRegularExpressionMatch m;
    if ((m = sxe.match(s)).hasMatch()) { q.season = m.captured(1).toInt(); q.episode = m.captured(2).toInt(); s.remove(m.capturedStart(), m.capturedLength()); }
    if ((m = season.match(s)).hasMatch()) { q.season = m.captured(1).toInt(); s.remove(m.capturedStart(), m.capturedLength()); }
    if ((m = episode.match(s)).hasMatch()) {
        const QString e = m.captured(1);
        q.episode = e.at(0).isDigit() ? e.toInt() : roman(e);
        if (q.episode > 0) s.remove(m.capturedStart(), m.capturedLength());
    }
    QString by;
    static const QRegularExpression byRe(QStringLiteral("\\sby\\s+(.+)$"));
    if ((m = byRe.match(s)).hasMatch()) { by = m.captured(1); s.remove(m.capturedStart(), m.capturedLength()); }
    static const QSet<QString> skip = {"the", "a", "an", "some", "my", "any"};
    for (const QString &w : fold(s).split(QLatin1Char(' '), Qt::SkipEmptyParts)) if (!skip.contains(w)) q.words << w;
    for (const QString &w : fold(by).split(QLatin1Char(' '), Qt::SkipEmptyParts)) if (!skip.contains(w)) q.byWords << w;
    return q;
}

int score(const QStringList &queryWords, const QString &text)
{
    if (queryWords.isEmpty()) return 0;
    const QStringList t = fold(text).split(QLatin1Char(' '), Qt::SkipEmptyParts);
    if (t.isEmpty()) return 0;
    QList<bool> used(t.size(), false);
    for (const QString &w : queryWords) {
        bool found = false;
        for (int i = 0; i < t.size() && !found; ++i) if (!used[i] && sameWord(w, t.at(i))) { used[i] = true; found = true; }
        if (!found) return 0;
    }
    int s = 100 * int(queryWords.size()) / int(t.size());                          // closer to exactly the words said, the better
    QStringList tt = t; tt.removeAll(QStringLiteral("the"));
    QStringList qq = queryWords; qq.removeAll(QStringLiteral("the"));
    if (tt == qq) s += 100;                                                          // exactly it
    return qMax(1, s);
}

bool episodeMatches(const QString &name, int season, int episode)
{
    if (episode <= 0) return true;
    const QString s = fold(name);
    static const QRegularExpression sxe(QStringLiteral("\\bs0*(\\d{1,2})\\s*e0*(\\d{1,3})\\b"));
    static const QRegularExpression nxm(QStringLiteral("\\b(\\d{1,2})x0*(\\d{1,3})\\b"));
    static const QRegularExpression word(QStringLiteral("\\b(?:episode|ep|part)\\s+0*(\\d{1,3}|[ivx]{1,5})\\b"));
    static const QRegularExpression eOnly(QStringLiteral("\\be0*(\\d{1,3})\\b"));
    QRegularExpressionMatchIterator it = sxe.globalMatch(s);
    while (it.hasNext()) { const auto m = it.next(); if (m.captured(2).toInt() == episode && (season <= 0 || m.captured(1).toInt() == season)) return true; }
    it = nxm.globalMatch(s);
    while (it.hasNext()) { const auto m = it.next(); if (m.captured(2).toInt() == episode && (season <= 0 || m.captured(1).toInt() == season)) return true; }
    it = word.globalMatch(s);
    while (it.hasNext()) {
        const auto m = it.next(); const QString e = m.captured(1);
        if ((e.at(0).isDigit() ? e.toInt() : roman(e)) == episode) return true;
    }
    it = eOnly.globalMatch(s);
    while (it.hasNext()) if (it.next().captured(1).toInt() == episode) return true;
    return false;
}

} // namespace MediaMatch
} // namespace hop
