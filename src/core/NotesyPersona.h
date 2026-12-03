// SPDX-License-Identifier: GPL-3.0-or-later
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

} // namespace NotesyPersona
} // namespace hop
