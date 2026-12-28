#include "researchnavigation.h"

#include <algorithm>

bool ResearchTarget::scripture() const {
    return kind == ResearchKind::Passage || kind == ResearchKind::Chapter || kind == ResearchKind::Verse;
}

bool ResearchTarget::valid() const {
    if (dataset.isEmpty()) return false;
    if (!scripture()) return !id.isEmpty();
    return !book.isEmpty() && chapter > 0 &&
           (kind == ResearchKind::Chapter || !first.isEmpty() || endChapter > chapter);
}

bool ResearchTarget::operator==(const ResearchTarget &other) const {
    return kind == other.kind && dataset == other.dataset && id == other.id && book == other.book &&
           chapter == other.chapter && first == other.first && last == other.last &&
           endChapter == other.endChapter;
}

bool ResearchNavigation::visit(const ResearchStop &stop) {
    if (!stop.target.valid()) return false;
    if (current() && current()->target == stop.target) {
        *current() = stop;
    } else {
        while (stops.size() > index + 1) stops.removeLast();
        stops.append(stop);
        if (stops.size() > limit) stops.removeFirst();
        index = stops.size() - 1;
    }
    recentStops.removeIf([&](const auto &item) { return item.target == stop.target; });
    recentStops.prepend(stop);
    if (recentStops.size() > limit) recentStops.removeLast();
    return true;
}

ResearchStop *ResearchNavigation::current() {
    return index < 0 ? nullptr : &stops[index];
}

const ResearchStop *ResearchNavigation::back() const {
    return index > 0 ? &stops.at(index - 1) : nullptr;
}

const ResearchStop *ResearchNavigation::forward() const {
    return index >= 0 && index + 1 < stops.size() ? &stops.at(index + 1) : nullptr;
}

void ResearchNavigation::rememberCurrent() {
    if (!current()) return;
    for (auto &stop : recentStops) {
        if (!(stop.target == current()->target)) continue;
        stop = *current();
        break;
    }
}

void ResearchNavigation::move(int direction) {
    if (direction == -1 && back()) --index;
    if (direction == 1 && forward()) ++index;
}

ResearchTarget savedResearchTarget(const QString &kind, const QString &id) {
    if (kind == "Library text") return {ResearchKind::Book, "testament:local-text-module", id};
    if (kind == "Download") return {ResearchKind::Transfer, "testament:transfer-queue-v1", id};
    if (kind == "Artwork") return {ResearchKind::Artwork, "testament:local-artwork", id};
    if (kind == "Media") return {ResearchKind::Media, "testament:local-media", id};
    if (kind == "Dictionary") return {ResearchKind::Dictionary, "ccel:easton-1897", id};
    if (kind == "Dictionary Smith") return {ResearchKind::Dictionary, "ccel:smith", id};
    if (kind == "Commentary Wesley") return {ResearchKind::Commentary, "ccel:wesley", id};
    if (kind == "Commentary Concise") return {ResearchKind::Commentary, "ccel:henry-concise", id};
    if (kind == "Commentary") return {ResearchKind::Commentary, "ccel:henry-volume-1", id};
    if (kind == "Journey") return {ResearchKind::Journey, id.startsWith("gen-") ? "testament:genesis-journeys-v1" : "testament:acts-journeys-v1", id};
    if (kind == "Atlas") return {ResearchKind::Place, "openbible:geo-2007", id};
    if (kind == "Lexicon") return {ResearchKind::LexicalEntry, "strongs:xml", id};
    if (kind == "Connections") return {ResearchKind::CrossReference, "openbible:cross-references", id};
    if (kind == "Genealogies") return {ResearchKind::Person, "testament:web-excerpts", id};
    if (kind == "Chronicles") return {ResearchKind::Event, "testament:web-excerpts", id};
    return {};
}
