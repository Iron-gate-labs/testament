#include "dccoffer.h"
#include <QRegularExpression>

DccOffer parseDccSend(const QString &body) {
    static const QRegularExpression syntax(R"re(^DCC SEND (?:"([^"]{1,100})"|([^ "\x00-\x1f]{1,100})) ([0-9]{1,10}) ([0-9]{1,5}) ([0-9]{1,10})$)re");
    if (body.size()>450 || body.contains('\r') || body.contains('\n')) return {};
    const auto match=syntax.match(body);
    if (!match.hasMatch()) return {};
    const auto name=match.captured(1).isEmpty()?match.captured(2):match.captured(1);
    if (name.startsWith('.') || name.contains(QRegularExpression(R"([/\\:\x00-\x1f\x7f])"))) return {};
    bool ok=false;
    const auto ip=match.captured(3).toUInt(&ok);
    const int port=match.captured(4).toInt();
    const auto size=match.captured(5).toLongLong();
    if (!ok || !ip || port<1 || port>65535 || size<1 || size>512LL*1024*1024) return {};
    return {name,QHostAddress(ip),port,size};
}

bool allowedDccEndpoint(const QHostAddress &address,bool fixtureLoopback) {
    if (address.protocol()!=QAbstractSocket::IPv4Protocol) return false;
    if (fixtureLoopback && address==QHostAddress::LocalHost) return true;
    if (!address.isGlobal() || address.isMulticast() || address.isLoopback()) return false;
    static const QList<QPair<QHostAddress,int>> blocked{
        {QHostAddress("0.0.0.0"),8},{QHostAddress("10.0.0.0"),8},{QHostAddress("100.64.0.0"),10},
        {QHostAddress("169.254.0.0"),16},{QHostAddress("172.16.0.0"),12},{QHostAddress("192.0.0.0"),24},
        {QHostAddress("192.0.2.0"),24},{QHostAddress("192.168.0.0"),16},{QHostAddress("198.18.0.0"),15},
        {QHostAddress("198.51.100.0"),24},{QHostAddress("203.0.113.0"),24},{QHostAddress("224.0.0.0"),3}
    };
    for (const auto &subnet:blocked) if (address.isInSubnet(subnet)) return false;
    return true;
}
