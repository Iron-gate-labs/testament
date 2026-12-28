#include "hebrewtext.h"

#include <QCryptographicHash>
#include <QFile>
#include <QRegularExpression>
#include <QSet>
#include <QXmlStreamReader>

QString HebrewToken::strongs() const {
    static const QRegularExpression plainNumber("^[1-9][0-9]{0,3}$");
    return word && plainNumber.match(lemma).hasMatch() ? "H" + lemma : QString{};
}

const QList<HebrewBook> &hebrewBooks() {
    static const QList<HebrewBook> inventory{
        {"Gen", "Genesis", "0526e5c9a5fb4d907847645f954ed3d1268fa69decbd872056cedd2668d86449", 50, 1533, 20612},
        {"Exod", "Exodus", "04868367cdacb6ccdc61488e923e20f918172042e6437842a0621f63ac5b847f", 40, 1213, 16713},
        {"Lev", "Leviticus", "e21e70265c9ef500182f8ccb4f4e1186e5a79e1169d24cef23cc479baf07b191", 27, 859, 11950},
        {"Num", "Numbers", "02e4febfcc027d10b3e35e4f091eae67a40d26f37b6254faac6b4af053fe4896", 36, 1289, 16413},
        {"Deut", "Deuteronomy", "04f8087442a1e67a631cd70f2ac4e42fe0a780ae132edb165a3a29f3f290358f", 34, 959, 14294},
        {"Josh", "Joshua", "a066200ab2269c0a86a2e9ba119a3d0fce8c5f7ecc44bb53ec134b83dffc6006", 24, 658, 10051},
        {"Judg", "Judges", "3b3a909f04041dbd52dc6b7293a96ce75d94db8a90fdeda878943db7b8fac57f", 21, 618, 9885},
        {"Ruth", "Ruth", "fb6a2660383c7176941cb87b2be182ef634b66d49d057635869f4d9cb1f0a11e", 4, 85, 1294},
        {"1Sam", "1 Samuel", "960432732c22286b82d80b6b25af8d10dc5f2e82a4e5e48b2e3a1b1eea17f3cb", 31, 811, 13264},
        {"2Sam", "2 Samuel", "e7793e141ed94eadbd2dfb23936abbb4062e81a7dcd41114a6e36644f50b8333", 24, 695, 11039},
        {"1Kgs", "1 Kings", "832ba10f605dce34c4888ee0a795d91edc2b293391d6ae9c36c36c6350761a3e", 22, 817, 13140},
        {"2Kgs", "2 Kings", "056db5393beaef0a1159d9bcaac7dfd865df9bab2eb240ea90e9fa3f0c0e7449", 25, 719, 12281},
        {"1Chr", "1 Chronicles", "8b59992b6607c6ca0fc423813be8cc244f011c1da32bc8485c0c0f581a897ed4", 29, 943, 10747},
        {"2Chr", "2 Chronicles", "507294e8ca0fcf31ec25fe62fa24a7f2581f53116519bf08cfe96ff85e9c99fb", 36, 822, 13316},
        {"Ezra", "Ezra", "fb28ff697d0ee17eba5b4db47fb7261ee1870cea0d5701bfc77c9e28d4138129", 10, 280, 3754},
        {"Neh", "Nehemiah", "be082e95c206469122455b9849d4dd08da50c817732d8198c1beece90402801a", 13, 405, 5312},
        {"Esth", "Esther", "f9b5b8adaf504dcac409bb6a27c9328967f47eeb4e920070cd53ef5301299019", 10, 167, 3045},
        {"Job", "Job", "7db3311184122f37a8fd52f3c7c0c4a6d2da7b77ee82f4fdb26bcba9171d297f", 42, 1070, 8343},
        {"Ps", "Psalms", "f8ca52eb40aff5bbcc69f5d9a4e6a668d93a5756d616e233986fa6602abec334", 150, 2527, 19587},
        {"Prov", "Proverbs", "964f99c00239b53b854c4686c99490c8d1ac7664784a30afdfc23781a3abb161", 31, 915, 6915},
        {"Eccl", "Ecclesiastes", "2dfc858d19048f6479eca33b9fe781c2d7e9059e9ae3ab0b37b802d3afec02bb", 12, 222, 2987},
        {"Song", "Song of Songs", "5cd6ae36d32c059aaf794af5a5eaed914ac643486db3e412eb0b969760db82ca", 8, 117, 1251},
        {"Isa", "Isaiah", "0807678de609bdef284bed5400b94ddab570d101b593c7f59ae1939015572fa2", 66, 1291, 16932},
        {"Jer", "Jeremiah", "1a7ad7bc26a2cae1d3964230e8eb73043bc1f32505cb86cd69a25261dc39f493", 52, 1364, 21836},
        {"Lam", "Lamentations", "be68fc6a913313367280c2596e28733ee8cf877c12a65227237733b40d0248c4", 5, 154, 1542},
        {"Ezek", "Ezekiel", "90bf8adfa66b2f6695c702263fe668755c99c6afc386202c12de4f704f5d4e46", 48, 1273, 18730},
        {"Dan", "Daniel", "bc69d0fa9708dacb11ea6d587509250bf1bcc1b4343eac2d6e97f8b41518fc0d", 12, 357, 5919},
        {"Hos", "Hosea", "f38ae44a3a97d142768bd5f4d40e77b69265184f9a5aec9e6af1b9b226e8daae", 14, 197, 2381},
        {"Joel", "Joel", "c0fefc6881afe949b023968106cdccc05a690734b8bb6e9aa48914d77e5369af", 4, 73, 957},
        {"Amos", "Amos", "6ad94c6a18076762f1a458720c62156d354e5111ee25719b7792b70792d0084d", 9, 146, 2042},
        {"Obad", "Obadiah", "1e893e552a7ed7e2e6d4048637ff5da8a2853a9e4432f4095cede80b959d850c", 1, 21, 291},
        {"Jonah", "Jonah", "1e1afcc3aaba1399d5c884ee106894c6bfca87c8c81fa57783ab75a923eee17d", 4, 48, 688},
        {"Mic", "Micah", "267e111adc1b941e32444816af07aa136ecde02cb315cd42597f78b393e67a01", 7, 105, 1396},
        {"Nah", "Nahum", "5993b28bdbee3c922e3e93002d343a655493e8bd45e3472f3b62d77beadcb62c", 3, 47, 558},
        {"Hab", "Habakkuk", "2592b212d816775adc8dac46bd0c46263982c308a186dde64dfb8239c57bd2d1", 3, 56, 671},
        {"Zeph", "Zephaniah", "eb5bd2a745fba1ffeed31dfafd834ce7c290929c992390be1a2b9451d22dea2e", 3, 53, 767},
        {"Hag", "Haggai", "26ebbae4fe491cf89ce70e1264cbcbf66a562b497cb214b677e67a9a43ad545c", 2, 38, 600},
        {"Zech", "Zechariah", "2e287c8d0e0abd3bf601eb8ef9b4ee6ca3ae12cf36c0ed1612a7dcca54a2e777", 14, 211, 3128},
        {"Mal", "Malachi", "1583e6a701406dce7b8c2bf85e3522ec31383756de130685fc7c2eb6df8964b2", 3, 55, 876},
    };
    return inventory;
}

QList<HebrewVerse> readHebrewRuth(const QString &filename) {
    return readHebrewBook(filename, hebrewBooks().at(7));
}

QList<HebrewVerse> readHebrewBook(const QString &filename, const HebrewBook &book) {
    QFile file(filename);
    if (!file.open(QIODevice::ReadOnly) || file.size() > 4 * 1024 * 1024) return {};
    const auto bytes = file.read(4 * 1024 * 1024 + 1);
    if (QCryptographicHash::hash(bytes,QCryptographicHash::Sha256).toHex() !=
        book.sha256.toLatin1()) return {};
    QXmlStreamReader xml(bytes);
    QList<HebrewVerse> verses;
    QSet<QString> labels, words;
    QSet<int> chapters;
    const QRegularExpression label("^" + QRegularExpression::escape(book.osis) +
                                   "\\.([1-9][0-9]*)\\.([1-9][0-9]*)$");
    while (!xml.atEnd()) {
        if (xml.readNext() != QXmlStreamReader::StartElement || xml.name() != u"verse") continue;
        const auto reference = xml.attributes().value("osisID").toString();
        const auto capture = label.match(reference);
        if (!capture.hasMatch() || labels.contains(reference)) return {};
        labels.insert(reference);
        HebrewVerse verse{capture.captured(1).toInt(), reference};
        chapters.insert(verse.chapter);
        while (xml.readNextStartElement()) {
            const bool word = xml.name() == u"w";
            if (!word && xml.name() != u"seg") {
                if (xml.name() != u"note") return {};
                xml.skipCurrentElement();
                continue;
            }
            const auto attributes = xml.attributes();
            HebrewToken token{{}, attributes.value("id").toString(),attributes.value("lemma").toString(),
                              attributes.value("morph").toString(),word};
            token.text = xml.readElementText(QXmlStreamReader::IncludeChildElements);
            if (word && (token.text.isEmpty() || token.id.isEmpty() || words.contains(token.id))) return {};
            if (word) words.insert(token.id);
            verse.tokens.append(token);
        }
        if (verse.tokens.isEmpty()) return {};
        verses.append(verse);
    }
    return !xml.hasError() && verses.size() == book.verses &&
        words.size() == book.words && chapters.size() == book.chapters ? verses : QList<HebrewVerse>{};
}
