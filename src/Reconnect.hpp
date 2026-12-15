#pragma once
#include "App.hpp"
#include <optional>

namespace sc {
// Only propose an explicit match. Never choose between two identical appearances.
inline std::optional<unsigned> reconnectIndex(const App& app, Ref ref, Word model, Appearance observed) {
    if (app.readOnly || !model || !(ref.a || ref.b) || !observed.outfit || !observed.visual) return {};
    std::optional<unsigned> match;
    for (unsigned i = 0; i < app.count(); ++i) {
        const auto& c = app.at(i);
        if (!c.persisted && c.ref == ref) return {};
        if (c.model != model || c.meet.appearance != observed) continue;
        if (match || !c.persisted || !validId(c.id)) return {};
        match = i;
    }
    return match;
}
// Ephemeral only. Keep the original portrait, history, name, model and first meeting.
inline bool reconnect(App& app, std::string_view expected, Ref ref, Word model, Appearance observed) {
    const auto i = reconnectIndex(app, ref, model, observed);
    if (!i || app.at(*i).id != expected) return false;
    auto& c = app.edit(*i);
    c.ref = ref;
    c.persisted = false;
    return true;
}
}  // namespace sc
