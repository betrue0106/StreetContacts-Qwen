#pragma once
#include "App.hpp"
#include "Text.hpp"
#include "Screen.hpp"
#include "Loc.hpp"
#include <windows.h>
#include <objidl.h>
#pragma warning(push)
#pragma warning(disable : 4458)
#include <gdiplus.h>
#pragma warning(pop)
#include <ctime>
#include <iterator>
#include <map>
#include <memory>
#include <cstring>
namespace sc {
struct Entry {
    std::string name, phone, portrait;
    long long date{};
    unsigned look{};
    bool operator==(const Entry&) const = default;
};
struct Bubble {
    bool mine{};
    std::string body;
    bool operator==(const Bubble&) const = default;
};
struct ViewState {
    std::array<Bubble, App::kThreadRows> thread{};
    std::size_t bubbles{}, lastMessage{}, totalMessages{};
    bool open{}, readOnly{}, confirm{}, sent{}, reply{};
    unsigned count{}, sel{}, button{}, confirmLeft{};  // confirmLeft : secondes avant expiration
    Screen screen{};
    App::Actions actions{};
    App::ThreadAction threadAction{};
    std::size_t rowsShown = App::kThreadRows;
    bool atHome = false;
    int whenMinutes{}, atMinute = -1, appointment = -1;  // invitation : delai choisi, heure visee, rendez-vous pris
    invite::Status invite{};
    std::array<Entry, 12> rows;
    bool operator==(const ViewState&) const = default;
};
inline ViewState snapshotOf(const App& a, AppMs t) {
    ViewState v;
    v.open = a.open;
    if (!a.open) return v;
    v.count = a.count();
    v.sel = a.sel;
    v.button = a.button;
    v.actions = a.actions();
    v.screen = a.screen;
    v.readOnly = a.readOnly;
    v.confirm = a.confirmDelete;
    v.confirmLeft = a.confirmLeft(t);
    for (unsigned i = 0; i < v.count; i++) {
        const auto& c = a.at(i);
        v.rows[i] = {c.name, c.phone, c.portrait, c.metAt, c.look};
    }
    if (v.sel < v.count) {
        v.sent = a.at(v.sel).sent;
        v.reply = a.replied(v.sel, t);
        v.invite = a.inviteStatus(v.sel);
        v.appointment = a.appointment(v.sel);
        if (a.screen == Screen::Thread) {
            v.threadAction = a.threadAction();
            v.rowsShown = a.threadRows();
            if (v.threadAction == App::ThreadAction::Invite) {
                v.atHome = a.when >= App::homeStart;
                v.whenMinutes = App::kWhen[a.when];
                if (v.whenMinutes && a.gameMinute) v.atMinute = (*a.gameMinute + v.whenMinutes) % invite::kDayMinutes;
            }
            const auto& messages = a.at(v.sel).messages;
            v.totalMessages = a.visibleMessages(t);
            const auto maxOffset = v.totalMessages > v.rowsShown ? v.totalMessages - v.rowsShown : 0;
            v.lastMessage = v.totalMessages - (std::min)(a.threadOffset, maxOffset);
            v.bubbles = (std::min)(v.lastMessage, v.rowsShown);
            for (std::size_t i = 0; i < v.bubbles; ++i) {
                const auto& msg = messages[v.lastMessage - v.bubbles + i];
                v.thread[i] = {msg.mine, msg.text};
            }
        }
    }
    return v;
}
// Le rendu est 100 % procedural (formes et textes GDI+) : aucune image fixe n'est requise.
// Seuls fichiers lus : les portraits photos\<id>.jpg, facultatifs (sans portrait -> pastille de couleur).
// load() ne fait donc que demarrer GDI+ ; status recoit le code GDI+ en cas d'echec.
// Portraits : decodes une seule fois puis gardes en memoire (cache borne, fil de rendu uniquement).
// Le JPEG est recopie dans un bitmap memoire : le fichier n'est pas garde ouvert. Un portrait absent
// n'est pas memorise (il peut arriver plus tard : copie differee de la photo).
struct Assets {
    static constexpr size_t kPortraitCache = 16;
    ULONG_PTR token{};
    std::wstring path;
    mutable std::map<std::string, std::unique_ptr<Gdiplus::Bitmap>> portraits;
    mutable unsigned decoded = 0;  // nombre de JPEG decodes (tests)
    bool load(const std::wstring& dir, int& status) {
        path = dir;
        Gdiplus::GdiplusStartupInput input;
        status = int(Gdiplus::GdiplusStartup(&token, &input, nullptr));
        if (status != Gdiplus::Ok) token = 0;
        return status == Gdiplus::Ok;
    }
    Gdiplus::Bitmap* portrait(const std::string& name) const {
        if (!validPortrait(name)) return nullptr;
        if (auto it = portraits.find(name); it != portraits.end()) return it->second.get();
        Gdiplus::Bitmap file((path + L"\\photos\\" + utf16(name)).c_str());
        if (file.GetLastStatus() != Gdiplus::Ok || !file.GetWidth() || !file.GetHeight()) return nullptr;
        auto copy =
            std::make_unique<Gdiplus::Bitmap>(int(file.GetWidth()), int(file.GetHeight()), PixelFormat32bppPARGB);
        {
            Gdiplus::Graphics g(copy.get());
            if (g.DrawImage(&file, 0, 0, int(file.GetWidth()), int(file.GetHeight())) != Gdiplus::Ok) return nullptr;
        }
        ++decoded;
        if (portraits.size() >= kPortraitCache) portraits.clear();
        return portraits.emplace(name, std::move(copy)).first->second.get();
    }
    static bool validPortrait(const std::string& n) {
        return n.size() > 4 && n.ends_with(".jpg") && validId(n.substr(0, n.size() - 4));
    }
    ~Assets() {
        portraits.clear();
        if (token) Gdiplus::GdiplusShutdown(token);
    }  // bitmaps liberes AVANT l'arret de GDI+
};
namespace glass {
using namespace Gdiplus;
// Palette
constexpr ARGB ink = 0xff162034, muted = 0xff505e72, blue = 0xff1261cd, danger = 0xffba3043, white = 0xffffffff,
               panel = 0xbfffffff, selRow = 0xf9ffffff, row = 0x76ffffff, selBorder = 0xff7fb4fc,
               rowBorder = 0xceffffff, heroFill = 0x955b9ddb;
// La maquette est dessinee en 400 x 728 puis agrandie pour remplir l'image kCanvasW x kCanvasH.
constexpr float kDesignScale = 1.36f;
constexpr ARGB kAvatarColors[] = {0xffbe426d, 0xffbd5e21, 0xff188363, 0xff7752ac, 0xff087992, 0xff3d65bf};
constexpr unsigned kListRows = 6;              // lignes visibles dans la liste
constexpr long long kMaxDate = 32503680000LL;  // 01/01/3000 : au-dela, date jugee invalide
// Police : Segoe UI ; texte chinois, japonais ou coreen -> premiere police CJK installee (GDI+ ne fait pas de
// substitution glyphe par glyphe). Les emoji s'affichent en monochrome, ou en carre si la police ne les a pas.
inline bool needsCjk(const std::wstring& s) {
    for (const wchar_t c : s)
        if ((c >= 0x2E80 && c <= 0x9FFF) || (c >= 0xAC00 && c <= 0xD7AF) || (c >= 0xF900 && c <= 0xFAFF) ||
            (c >= 0xFF00 && c <= 0xFFEF))
            return true;
    return false;
}
inline const wchar_t* fontFor(const std::wstring& s) {
    if (!needsCjk(s)) return L"Segoe UI";
    static const wchar_t* const cjk = [] {
        for (const wchar_t* n : {L"Yu Gothic UI", L"Meiryo UI", L"Microsoft YaHei UI", L"Malgun Gothic"})
            if (FontFamily(n).IsAvailable()) return n;
        return L"Segoe UI";
    }();
    return cjk;
}
// Statut de l'invitation pour la fiche courante (ligne discrete sous le nom, dans la conversation).
inline std::wstring statusLine(const ViewState& v) {
    using S = invite::Status;
    switch (v.invite) {
    case S::None: return {};
    case S::Sent: return wtr("invite.status.sent");
    case S::Scheduled: return utf16(trf("invite.status.at", gameClock(v.appointment).c_str()));
    case S::Checking: return wtr("invite.status.checking");
    case S::Coming: return wtr("meet.coming");
    case S::Together: return wtr("meet.near");
    case S::Declined: return wtr("invite.status.declined");
    case S::Cancelled: return wtr("invite.status.cancelled");
    case S::Ended: return wtr("meet.ended");
    case S::Failed: return wtr("meet.failed");
    }
    return {};
}
struct Painter {
    Graphics& g;
    void card(int x, int y, int w, int h, int r, ARGB color, ARGB border = 0) {
        int d = r * 2;
        GraphicsPath p;
        p.AddArc(x, y, d, d, 180, 90);
        p.AddArc(x + w - d, y, d, d, 270, 90);
        p.AddArc(x + w - d, y + h - d, d, d, 0, 90);
        p.AddArc(x, y + h - d, d, d, 90, 90);
        p.CloseFigure();
        SolidBrush b(color);
        g.FillPath(&b, &p);
        if (border) {
            Pen pen(border, 1.3f);
            g.DrawPath(&pen, &p);
        }
    }
    void text(std::wstring s, int x, int y, int w, int sz, ARGB color = ink, bool bold = false, bool center = false) {
        Font font(fontFor(s), float(sz), bold ? FontStyleBold : FontStyleRegular, UnitPixel);
        SolidBrush b(color);
        StringFormat fmt;
        fmt.SetFormatFlags(StringFormatFlagsNoWrap);
        fmt.SetTrimming(StringTrimmingEllipsisCharacter);
        if (center) fmt.SetAlignment(StringAlignmentCenter);
        g.DrawString(s.c_str(), -1, &font, RectF(float(x), float(y), float(w), float(sz * 2)), &fmt, &b);
    }
    bool photo(const Assets& a, const Entry& e, int x, int y, int w, int h, bool circle) {
        Bitmap* pim = a.portrait(e.portrait);
        if (!pim) return false;
        Bitmap& im = *pim;
        int iw = int(im.GetWidth()), ih = int(im.GetHeight());
        int sw = std::min(iw, ih * w / h), sh = std::min(ih, iw * h / w);
        GraphicsPath p;
        if (circle)
            p.AddEllipse(x, y, w, h);
        else {
            int d = 36;
            p.AddArc(x, y, d, d, 180, 90);
            p.AddArc(x + w - d, y, d, d, 270, 90);
            p.AddArc(x + w - d, y + h - d, d, d, 0, 90);
            p.AddArc(x, y + h - d, d, d, 90, 90);
            p.CloseFigure();
        }
        auto save = g.Save();
        g.SetClip(&p, CombineModeIntersect);
        auto res = g.DrawImage(&im, Rect(x, y, w, h), (iw - sw) / 2, (ih - sh) / 2, sw, sh, UnitPixel);
        g.Restore(save);
        return res == Ok;
    }
    void avatar(const Assets& a, const Entry& e, int x, int y, int n) {
        if (photo(a, e, x, y, n, n, true)) return;
        SolidBrush b(kAvatarColors[e.look % std::size(kAvatarColors)]);
        g.FillEllipse(&b, x, y, n, n);
        text(utf16(e.name).substr(0, 1), x, y + n / 5, n, n * 43 / 100, white, true, true);
    }
    void draw(const Assets& a, const ViewState& v) {
        g.SetSmoothingMode(SmoothingModeAntiAlias);
        g.SetInterpolationMode(InterpolationModeHighQualityBicubic);
        g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
        g.ScaleTransform(kDesignScale, kDesignScale);
        card(2, 2, 396, 724, 42, 0xe7edf1f8, 0xfaffffff);
        card(7, 7, 386, 714, 38, 0x4effffff, 0x9fffffff);
        card(22, 24, 34, 34, 17, ink);
        text(L"S", 22, 28, 34, 18, 0xffffffff, true, true);
        text(L"StreetContacts", 64, 29, 220, 16, ink, true);
        card(301, 25, 76, 32, 16, 0xbfffffff, 0xffffffff);
        text(std::to_wstring(v.count) + L" / " + std::to_wstring(App::kMax), 301, 30, 76, 15, blue, true, true);
        const auto& e = v.rows[v.sel < App::kMax ? v.sel : 0];
        if (v.screen == Screen::List) {
            text(wtr("list.title"), 21, 72, 350, 36, ink, true);
            if (!v.count) {
                card(24, 213, 352, 239, 30, 0x9effffff, 0xffffffff);
                card(168, 247, 64, 50, 14, 0xffdce9ff);
                card(185, 241, 30, 14, 6, 0xffdce9ff);
                SolidBrush l(blue);
                g.FillEllipse(&l, 187, 259, 26, 26);
                SolidBrush w(0xffffffff);
                g.FillEllipse(&w, 192, 264, 16, 16);
                text(wtr("list.empty.title"), 26, 320, 348, 24, ink, true, true);
                text(wtr("list.empty.line1"), 22, 363, 356, 17, muted, false, true);
                text(wtr("list.empty.line2"), 16, 390, 368, 17, muted, false, true);
            }
            unsigned start = v.sel >= kListRows ? v.sel - (kListRows - 1) : 0;
            for (unsigned i = start; i < v.count && i < start + kListRows; ++i) {
                const auto& c = v.rows[i];
                int y = 134 + int(i - start) * 85;
                bool on = i == v.sel;
                card(18, y, 364, 78, 23, on ? selRow : row, on ? selBorder : rowBorder);
                avatar(a, c, 32, y + 12, 54);
                text(utf16(c.name), 99, y + 10, 230, 21, ink, true);
                text(utf16(c.phone), 99, y + 40, 235, 16, muted);
                text(L"›", 340, y + 12, 30, 31, on ? blue : muted);
            }
        } else if (v.screen == Screen::Detail) {
            if (!photo(a, e, 24, 86, 352, 196, false)) card(24, 86, 352, 196, 22, heroFill);
            card(148, 224, 104, 104, 52, 0xffffffff);
            avatar(a, e, 152, 228, 96);
            text(utf16(e.name), 10, 330, 380, 30, ink, true, true);
            text(utf16(e.phone), 10, 373, 380, 18, muted, false, true);
            card(24, 417, 352, 98, 22, 0xbfffffff, 0xffffffff);
            // date de la rencontre, puis l'heure en dessous (formats de la langue choisie)
            tm t{};
            wchar_t date[64] = {}, hour[64] = {};
            const bool dated = e.date > 0 && e.date < kMaxDate && localtime_s(&t, &e.date) == 0 &&
                               wcsftime(date, std::size(date), wtr("detail.date.strftime").c_str(), &t) > 0 &&
                               wcsftime(hour, std::size(hour), wtr("detail.time.strftime").c_str(), &t) > 0;
            text(dated ? std::wstring(date) : wtr("detail.date.unknown"), 40, 432, 320, 20, ink, true, true);
            if (dated) text(hour, 40, 468, 320, 17, muted, false, true);
            using Actions = App::Actions;
            const int count = v.actions == Actions::Basic ? 2 : v.actions == Actions::Ending ? 1 : 3;
            for (int i = 0; i < count; ++i) {
                bool on = v.button == unsigned(i);
                const bool compact = count == 3;
                const bool remove = i == count - 1 && (v.actions == Actions::Invite || v.actions == Actions::Basic);
                int y = compact ? 522 + i * 49 : 539 + i * 63;
                ARGB c = remove || i == 2 ? danger : blue;
                card(24, y, 352, compact ? 44 : 53, 22, on ? c : 0xd9ffffff, white);
                const std::wstring del = v.confirm ? utf16(trf("detail.confirm", v.confirmLeft)) : wtr("detail.delete");
                const auto label = !i ? wtr("detail.messages") : remove ? del : i == 2 ? wtr("meet.end") :
                    wtr(v.actions == Actions::Invite ? "meet.start" : v.actions == Actions::Waiting ? "meet.follow" : "meet.wait");
                text(label, 24, y + (compact ? 9 : 12), 352, compact ? 17 : 19, on ? white : c, true, true);
                if (remove && v.confirm) {  // barre qui se vide jusqu'a l'expiration
                    const int full = 300, w = int(full * v.confirmLeft / ((App::kConfirmDelay + 999) / 1000));
                    card(50, y + (compact ? 37 : 44), full, 5, 2, 0x55ffffff);
                    if (w > 0) card(50, y + (compact ? 37 : 44), w, 5, 2, white);
                }
            }
        } else {
            avatar(a, e, 163, 85, 74);
            text(utf16(e.name), 12, 165, 376, 25, ink, true, true);
            if (const auto status = statusLine(v); !status.empty()) text(status, 12, 192, 376, 14, muted, false, true);
            if (v.bubbles) {
                for (std::size_t i = 0; i < v.bubbles; ++i) {
                    const auto& msg = v.thread[i];
                    const int x = msg.mine ? 68 : 18, y = 213 + 105 * int(i);
                    card(x, y, 314, 95, 24, msg.mine ? blue : selRow);
                    const auto body = utf16(msg.body);
                    Font font(fontFor(body), 17.f, FontStyleRegular, UnitPixel);
                    SolidBrush brush(msg.mine ? white : ink);
                    StringFormat fmt;
                    fmt.SetLineAlignment(StringAlignmentCenter);
                    fmt.SetTrimming(StringTrimmingEllipsisCharacter);
                    g.DrawString(body.c_str(), -1, &font, RectF(float(x + 15), float(y + 9), 284.f, 77.f), &fmt,
                                 &brush);
                }
                if (v.totalMessages > v.rowsShown) {
                    const auto range = std::to_wstring(v.lastMessage - v.bubbles + 1) + L"–" +
                                       std::to_wstring(v.lastMessage) + L" / " + std::to_wstring(v.totalMessages);
                    text(L"↑  " + range + L"  ↓", 20, 637, 360, 15, muted, false, true);
                } else if (v.reply && !v.thread[v.bubbles - 1].mine) {
                    text(wtr("thread.read"), 266, 213 + int(v.bubbles) * 105, 110, 14, muted, false, true);
                }
            } else if (v.sent) {
                card(77, 244, 300, 93, 26, blue);
                text(wtr("thread.me.line1"), 94, 262, 270, 18, white);
                text(wtr("thread.me.line2"), 94, 290, 270, 18, white);
                if (v.reply) {
                    text(wtr("thread.read"), 328, 344, 45, 14, muted);
                    card(22, 386, 296, 93, 26, 0xf9ffffff, white);
                    text(wtr("thread.her.line1"), 41, 403, 260, 18);
                    text(wtr("thread.her.line2"), 41, 431, 260, 18);
                }
            } else if (v.threadAction == App::ThreadAction::Send) {
                text(wtr("thread.preview"), 12, 524, 376, 17, muted, false, true);
            }
            if (v.threadAction != App::ThreadAction::None) {  // un seul bouton d'action en bas du fil
                using TA = App::ThreadAction;
                const bool cancel = v.threadAction == TA::Cancel;
                card(24, 576, 352, 57, 26, cancel ? danger : blue);
                std::wstring label = wtr(v.threadAction == TA::Send ? "thread.send" : cancel ? "thread.cancel" :
                                         v.atHome ? "home.now" : "thread.invite");
                if (v.threadAction == TA::Invite && v.atMinute >= 0)
                    label = utf16(trf(v.atHome ? "home.at" : "thread.invite.at", gameClock(v.atMinute).c_str()));
                if (v.threadAction == TA::Invite) label = L"‹  " + label + L"  ›";
                text(label, 24, 591, 352, 19, white, true, true);
            }
        }
        const char* hint = v.readOnly                          ? "hint.readonly"
                           : v.screen == Screen::Detail        ? "hint.detail"
                           : v.screen == Screen::Thread &&
                                   v.threadAction == App::ThreadAction::Invite ? "hint.invite"
                                                                               : "hint.list";
        text(wtr(hint), 12, 676, 376, 15, muted, false, true);
    }
};
inline bool render(const Assets& a, const ViewState& v, std::vector<unsigned char>& out) {
    out.assign(size_t(kCanvasW) * kCanvasH * 4, 0);
    Bitmap bm(kCanvasW, kCanvasH, kCanvasW * 4, PixelFormat32bppARGB, out.data());
    {
        Graphics g(&bm);
        Painter{g}.draw(a, v);
    }
    for (size_t i = 0; i < out.size(); i += 4) std::swap(out[i], out[i + 2]);
    return true;
}
}  // namespace glass
}  // namespace sc
