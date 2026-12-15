#pragma once
#include "App.hpp"
#include "probe/Watch.hpp"
#include <cmath>

namespace sc {
// Diagnostic only. Matching reference + model cannot establish identity after handle reuse.
enum class Match { Archived, Unknown, Different, Distant, Nearby };
template<class Read, class Distance>
Match inspectContact(const Contact& contact, Read read, Distance distance) {
    if (contact.persisted) return Match::Archived;
    if (!contact.model || !(contact.ref.a || contact.ref.b)) return Match::Unknown;
    Seen seen{};
    if (!read(contact.ref, seen)) return Match::Unknown;
    if (!(seen.ref == contact.ref) || seen.model != contact.model || !seen.female) return Match::Different;
    const double d = distance(contact.ref);
    if (!std::isfinite(d) || d < 0) return Match::Unknown;
    return d <= 8.0 ? Match::Nearby : Match::Distant;
}
inline const char* matchLabel(Match result) {
    switch (result) {
    case Match::Archived: return "fiche restauree, aucune reference";
    case Match::Unknown: return "reference non verifiable";
    case Match::Different: return "cible differente";
    case Match::Distant: return "modele concordant, cible eloignee";
    case Match::Nearby: return "modele concordant a proximite, identite non garantie";
    }
    return "inconnu";
}
}
