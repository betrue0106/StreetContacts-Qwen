#pragma once
// "photo" partie pure (aucune native), testable hors jeu.
#include <cstdint>
#include "TargetProbe.hpp"
namespace sc {
using Ms = std::uint64_t;

// derniere personne humaine cadree, avec son sexe ; les objets ne l'effacent pas.
struct Seen {
    Ref ref{};
    Word model = 0;
    bool female = false;
};
// Suit aussi depuis quand la MEME personne reste cadree (trou max kGap entre deux lectures).
class RecentPerson {
    Seen seen_{};
    Ms at_ = 0, since_ = 0;
    bool has_ = false;

public:
    static constexpr Ms kGap = 750;
    void see(const Seen& s, Ms now) {
        const bool same = has_ && s.ref == seen_.ref && now >= at_ && now - at_ <= kGap;
        if (!same) since_ = now;
        seen_ = s;
        at_ = now;
        has_ = true;
    }
    void clear() { has_ = false; }
    bool recent(Ms now, Ms maxAge, Seen& out, Ms& age) const {
        if (!has_ || now < at_ || now - at_ > maxAge) return false;
        out = seen_;
        age = now - at_;
        return true;
    }
    Ms held() const { return has_ ? at_ - since_ : 0; }  // duree de cadrage continu
};

// confirmation F2 apres une photo valide (5 s).
class Confirm {
    Seen who_{};
    Ms deadline_ = 0;
    bool armed_ = false;

public:
    static constexpr Ms kWindow = 5000;
    void arm(const Seen& s, Ms now) {
        who_ = s;
        deadline_ = now + kWindow;
        armed_ = true;
    }
    bool armed(Ms now) {
        if (armed_ && now > deadline_) armed_ = false;
        return armed_;
    }
    bool take(Ms now, Seen& out) {
        if (!armed(now)) return false;
        out = who_;
        armed_ = false;
        return true;
    }
    void cancel() { armed_ = false; }
};

// Regle "vrai portrait" : proche ET cadree assez longtemps.
constexpr double kPortraitMax = 2.5;
constexpr Ms kPortraitHold = 1000;
inline bool isPortrait(double dist, Ms held) { return dist >= 0.0 && dist <= kPortraitMax && held >= kPortraitHold; }

// derniere personne cadree pendant que le telephone est sorti.
class RecentSighting {
    Ref ref_{};
    Ms at_ = 0;
    bool has_ = false;

public:
    // true si c'est une reference differente de la precedente (pour ne journaliser que les changements)
    bool see(const Ref& r, Ms now) {
        const bool fresh = !has_ || !(r == ref_);
        ref_ = r;
        at_ = now;
        has_ = true;
        return fresh;
    }
    void clear() { has_ = false; }
    // la derniere reference vue il y a au plus maxAge ms (horloge qui recule = rien)
    Result recent(Ms now, Ms maxAge, Ms& age) const {
        if (!has_ || now < at_ || now - at_ > maxAge) return {};
        age = now - at_;
        return ref_;
    }
};

// Cadence : true au plus une fois par periode ; robuste a une horloge qui recule.
class Every {
    Ms period_, last_ = 0;
    bool started_ = false;

public:
    explicit Every(Ms period) : period_(period) {}
    bool due(Ms now) {
        if (!started_ || now < last_ || now - last_ >= period_) {
            last_ = now;
            started_ = true;
            return true;
        }
        return false;
    }
};

// Valeur surveillee : signale chaque changement (le premier releve compte comme changement).
class Watched {
    long long value_ = 0;
    bool known_ = false;

public:
    // renvoie true si la valeur a change ; previous recoit l'ancienne valeur (0 si inconnue)
    bool update(long long v, long long& previous) {
        previous = value_;
        const bool changed = !known_ || v != value_;
        value_ = v;
        known_ = true;
        return changed;
    }
    bool known() const { return known_; }
    long long value() const { return value_; }
};
}  // namespace sc
