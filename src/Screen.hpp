#pragma once
#include <algorithm>
namespace sc {
// Image de l'application envoyee au canvas VISE (pixels)
inline constexpr int kCanvasW = 544, kCanvasH = 990;
// Panneau : 52 % de la hauteur de l'ecran (ou 45 % de la largeur), proportions 1:1,82, colle a 96,7 % a droite
inline constexpr double kPanelHeight = .52, kPanelWidth = .45, kPanelAspect = 1.82, kPanelRight = .967;
struct Placement {
    double x{}, y{}, w{}, h{};
    int cw = 800, ch = 1000;
    bool ok() const { return w > 0 && h > 0; }
    bool operator==(const Placement&) const = default;
};
inline Placement placeFor(int vw, int vh) {
    double h = std::min(vh * kPanelHeight, vw * kPanelWidth * kPanelAspect), w = h / kPanelAspect;
    return {vw * kPanelRight - w, (vh - h) / 2, w, h, kCanvasW, kCanvasH};
}
}  // namespace sc
