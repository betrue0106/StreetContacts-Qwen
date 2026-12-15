#pragma once
// Nouvel essai avec delai croissant (partie pure, testable hors jeu).
// fail() double le delai a chaque echec, entre kFirst et kMax ; ok() repart de zero.
#include <cstdint>
namespace sc {
class Retry {
public:
    using Ms = std::uint64_t;
    Retry(Ms first, Ms max) : first_(first), max_(max), delay_(first) {}
    bool due(Ms now) const { return now >= next_; }
    void fail(Ms now) {
        ++failures_;
        next_ = now + delay_;
        delay_ = delay_ * 2 > max_ ? max_ : delay_ * 2;
    }
    void ok() {
        failures_ = 0;
        next_ = 0;
        delay_ = first_;
    }
    unsigned failures() const { return failures_; }

private:
    Ms first_, max_, delay_, next_ = 0;
    unsigned failures_ = 0;
};
}  // namespace sc
