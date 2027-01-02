// SPDX-License-Identifier: LicenseRef-REE-2.0
#pragma once

#include <QString>
#include <QStringList>

namespace hop {

// Who Notesy is. The text is kept short on purpose: small models (1B to 3B) follow a short card far better than a long one.
namespace NotesyPersona {

QString name();                    // "Notesy"
// the card the model is given before the conversation (every turn)
QString systemPrompt();
// the card for one line in a pretend live chat (`where`: what is on screen, from the page the person filled in)
QString quickPrompt(const QString &where);
// how she says hello when a chat is new (picked by the number given, so a test can pick one)
QString greeting(int pick);
int greetingCount();

// A reply as it streams in: `soFar` plus the next `piece`, tidied. No blank space at the start, never more than one blank line in a row,
// and `*runaway` becomes true when the model has only been writing blank space for a long stretch (some models never find their end-of-reply
// mark and would go on until the length limit: the caller stops them there).
QString appendReplyPiece(const QString &soFar, const QString &piece, int *blankRun, bool *runaway);   // blankRun: blank characters in a row so far in the raw stream (start at 0)
// A whole reply cleaned the same way (for what is shown, and for chats saved before this existed)
QString tidyReply(const QString &text);

} // namespace NotesyPersona
} // namespace hop
