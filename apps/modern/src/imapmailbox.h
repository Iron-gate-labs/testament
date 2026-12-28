#pragma once
#include <QByteArray>
#include <QString>

// International IMAP mailbox names.
//
// Testament stores every IMAP mailbox in its RFC 3501 modified UTF-7 form. That form is pure
// ASCII, is what IMAP4rev1 servers list unless UTF-8 is enabled, and is identical to the
// mailbox name for ASCII folders, so existing mappings, cache scopes and cached slots keep
// their identity. Conversion happens only at the edges:
//   * server bytes  -> stored name  (fromWire, once, using the connection's negotiated mode)
//   * stored name   -> server bytes (toWire, once, using the connection's negotiated mode)
//   * stored name   -> person       (display)
//   * typed name    -> stored name  (fromDisplay)
// so a name is never encoded twice.
namespace ImapMailbox {
QByteArray encodeUtf7(const QString &name);
// Strict decoding: rejects malformed, non-canonical or unpaired-surrogate sequences.
QString decodeUtf7(const QByteArray &wire, bool *ok = nullptr);
QString display(const QString &stored);
// Typed text is Unicode. Text that is already a canonical modified UTF-7 name with at least one
// encoded run (as copied from a server listing) is accepted unchanged instead of re-encoded.
QString fromDisplay(const QString &typed);
// `utf8` is true only on a connection where the server confirmed ENABLE UTF8=ACCEPT.
QByteArray toWire(const QString &stored, bool utf8);
QString fromWire(const QByteArray &wire, bool utf8, bool *ok = nullptr);
// True when the decoded name contains characters outside ASCII.
bool international(const QString &stored);
}
