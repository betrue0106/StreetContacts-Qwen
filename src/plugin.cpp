// StreetContacts (version : src/Version.hpp) pour VISE : application "StreetContacts" dans la grille du telephone.
// - tuile dans le telephone ; en l'ouvrant, l'application s'affiche a droite de l'ecran ;
// - clavier : fleches, Entree, Retour arriere ; manette Xbox (XInput) ou, a defaut, actions du jeu ;
// - photo d'une passante en portrait proche (<= 2,5 m, cadree >= 1 s) puis F2 = nouveau contact ;
// - notifications du jeu (toast), contacts dans plugins\StreetContacts\contacts.json (jamais dans les sauvegardes).
// Natives : 13 lectures deja validees en jeu, aucune ecriture sur le jeu.
#include <windows.h>
#include <objbase.h>
#include <vise.hpp>
#include <vise_game.hpp>
#include <vise_luau.h>
#include <vise/game_ui.hpp>
#include "Persist.hpp"
#include "PhotoVise.hpp"
#include "CompanionVise.hpp"
#include "ContactCheck.hpp"
#include "AppearanceVise.hpp"
#include "OutfitCapture.hpp"
#include "SpawnVise.hpp"
#include "Home.hpp"
#include "GameClock.hpp"
#include "Reconnect.hpp"
#include "probe/CompanionProbe.hpp"
#include "Screen.hpp"
#include "View.hpp"
#include "Gallery.hpp"
#include "PadVise.hpp"
#include "Version.hpp"
#include "Retry.hpp"
#include "Loc.hpp"
#include "Settings.hpp"
#include "Sound.hpp"
#include <atomic>
#include <cstdarg>
#include <type_traits>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace {
using sc::kVersion;
// Delais (ms)
constexpr sc::Ms kBridgeRetryMs = 2000;                                // pont d'affichage VISE absent
constexpr sc::Ms kUploadRetryFirstMs = 100, kUploadRetryMaxMs = 2000;  // envoi d'image refuse
constexpr unsigned kGameUiRetryMs = 1000;                              // interface du jeu pas encore prete
constexpr sc::Ms kRenderWaitMs = 250;                                  // reveil du fil de rendu sans demande
constexpr sc::Ms kIgnoreAfterOpenMs = 280;                             // touches ignorees juste apres l'ouverture
constexpr sc::Ms kIgnoreAfterPhoneMs = 300;                            // ... et quand le telephone change d'etat
constexpr sc::Ms kAimEveryMs = 250;                                    // lecture de la cible visee
constexpr sc::Ms kPortraitRetryMs = 750;                               // photo pas encore ecrite par le jeu
constexpr sc::Ms kRecentPersonMs = 2000;                               // personne cadree "recemment" pour la photo
constexpr float kToastSeconds = 4.f;
constexpr unsigned kLoggedRenders = 3;  // premiers rendus journalises
// Journal : une ligne fait au plus kLogLine-1 octets ; au-dela elle est tronquee et finit par "...".
constexpr size_t kLogLine = 1024;
vise::Host g_host;
vise_handle_t g_fiber{}, g_hud{}, g_key{};
std::atomic<bool> g_stop{false};
HMODULE g_module = nullptr;
sc::Settings g_settings;    // lus au chargement du plugin, en lecture seule ensuite
sc::sound::Player g_sound;  // charge au chargement du plugin, joue depuis le fil du script

void logf(vise_log_level_t lvl, const char* fmt, ...) {
    char line[kLogLine];
    va_list ap;
    va_start(ap, fmt);
    const int n = std::vsnprintf(line, sizeof line, fmt, ap);
    va_end(ap);
    if (n < 0) return;
    if (size_t(n) >= sizeof line) std::memcpy(line + sizeof line - 4, "...", 4);  // troncature visible
    g_host.log(lvl, std::string(sc::kLogTag) + line);
}
sc::Ms nowMs() {
    return static_cast<sc::Ms>(
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch())
            .count());
}
// ...\plugins\StreetContacts : calcule une seule fois (premier appel, apres que g_module est connu).
// Chemin long accepte (jusqu'a 32 767 caracteres), espaces et accents compris (UTF-16 de bout en bout).
const std::wstring& dataDir() {
    static const std::wstring dir = [] {
        std::wstring p(MAX_PATH, L'\0');
        for (;;) {
            const DWORD n = GetModuleFileNameW(g_module, p.data(), DWORD(p.size()));
            if (n < p.size() || p.size() >= 32768) {
                p.resize(n);
                break;
            }
            p.resize(p.size() * 2);
        }
        const size_t cut = p.find_last_of(L"\\/");
        return (cut == std::wstring::npos ? std::wstring(L".") : p.substr(0, cut)) + L"\\StreetContacts";
    }();
    return dir;
}
template <class Fn>
Fn coreFn(const char* name) {
    const HMODULE core = GetModuleHandleW(L"vise_core.dll");
    return core ? reinterpret_cast<Fn>(reinterpret_cast<void*>(GetProcAddress(core, name))) : nullptr;
}
#define SC_HAS(table, field)                                                                                           \
    ((table).size >= offsetof(std::remove_reference_t<decltype(table)>, field) + sizeof((table).field) && (table).field)

// ---------------- clavier (thread fenetre : aucune native ici) ----------------
enum : unsigned { kF2 = 1, kUp = 2, kDown = 4, kEnter = 8, kBack = 16, kLeft = 32, kRight = 64, kReconnect = 128, kSetHome = 256, kCheckHome = 512 };
std::atomic<unsigned> g_keys{0};
void VISE_CALL onKey(void*, uint32_t vk, int32_t down, uint32_t mods) {
    if (!down || (mods & (VISE_KEY_MOD_REPEAT | VISE_KEY_MOD_ALT | VISE_KEY_MOD_CTRL))) return;
    unsigned bit = 0;
    switch (vk) {
    case VK_F3:
    case VK_F4:
        if (!(mods & VISE_KEY_MOD_SHIFT)) return;
        bit = vk == VK_F3 ? kSetHome : kCheckHome;
        break;
    case VK_F2:
        bit = (mods & VISE_KEY_MOD_SHIFT) ? kReconnect : kF2;
        break;
    case VK_UP:
        bit = kUp;
        break;
    case VK_DOWN:
        bit = kDown;
        break;
    case VK_LEFT:
        bit = kLeft;
        break;
    case VK_RIGHT:
        bit = kRight;
        break;
    case VK_RETURN:
        bit = kEnter;
        break;
    case VK_BACK:
        bit = kBack;
        break;
    default:
        return;
    }
    g_keys.fetch_or(bit);
}

// ---------------- rendu (fil de rendu dedie : composition + perspective) ----------------
struct Frame {
    std::vector<std::uint8_t> rgba;
    sc::ViewState state;
    sc::Placement place;
    unsigned serial = 0, openGen = 0;
};
std::mutex g_mx;
std::condition_variable g_cv;
sc::ViewState g_want;  // etat demande par le fil du jeu
bool g_wantSet = false;
unsigned g_wantOpenGen = 0;         // +1 a chaque ouverture de l'application (sous g_mx)
std::atomic<int> g_vw{0}, g_vh{0};  // taille de l'image (fournie par le rappel HUD)
Frame g_frame;                      // dernier rendu pret
bool g_visible = false;             // application affichee (sous g_mx, decide en meme temps que g_want)
std::thread g_render;
std::atomic<bool> g_assetsOk{false}, g_assetsFailed{false};

void renderLoop() {
    const HRESULT co = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    sc::Assets assets;  // rendu procedural : seul GDI+ doit demarrer (les portraits sont facultatifs)
    int gdiStatus = 0;
    if (assets.load(dataDir(), gdiStatus)) {
        g_assetsOk = true;
        logf(VISE_LOG_INFO, "rendu Glass initialise");
    } else {
        g_assetsFailed = true;
        logf(VISE_LOG_ERROR, "GDI+ n'a pas demarre (statut %d) : application invisible", gdiStatus);
    }
    sc::ViewState done;
    sc::Placement donePlace;
    bool any = false;
    unsigned serial = 0;
    while (!g_stop && g_assetsOk) {
        sc::ViewState want;
        sc::Placement place;
        unsigned gen = 0;
        {
            std::unique_lock<std::mutex> lk(g_mx);
            g_cv.wait_for(lk, std::chrono::milliseconds(kRenderWaitMs), [&] {
                return g_stop.load() ||
                       (g_wantSet && g_vw > 0 && (!any || g_want != done || !(sc::placeFor(g_vw, g_vh) == donePlace)));
            });
            if (g_stop) break;
            if (!g_wantSet || g_vw <= 0) continue;
            want = g_want;
            gen = g_wantOpenGen;
            place = sc::placeFor(g_vw, g_vh);
            if (any && want == done && place == donePlace) continue;
        }
        if (!place.ok() || !want.open) {
            done = want;
            donePlace = place;
            any = true;
            continue;
        }
        const auto t0 = std::chrono::steady_clock::now();
        Frame f;
        if (!sc::glass::render(assets, want, f.rgba)) continue;
        f.state = want;
        f.place = place;
        f.serial = ++serial;
        f.openGen = gen;
        const long long ms =
            std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
        if (serial <= kLoggedRenders)
            logf(VISE_LOG_INFO, "rendu #%u : %dx%d en %lld ms", serial, place.cw, place.ch, ms);
        {
            std::lock_guard<std::mutex> lk(g_mx);
            g_frame = std::move(f);
        }
        done = want;
        donePlace = place;
        any = true;
    }
    if (SUCCEEDED(co)) CoUninitialize();
}

// ---------------- affichage (fil de rendu de l'overlay VISE) ----------------
vise_luau_ui_bridge_v1 g_bridge{};
bool g_bridgeOk = false;
sc::Retry g_bridgeRetry{kBridgeRetryMs, kBridgeRetryMs};  // pont absent : nouvel essai toutes les 2 s
uint32_t g_canvas = 0;
int g_canvasW = 0, g_canvasH = 0;
unsigned g_uploaded = 0;  // dernier rendu reellement envoye au canvas
sc::Retry g_uploadRetry{kUploadRetryFirstMs, kUploadRetryMaxMs};
sc::ViewState g_shownState;
sc::Placement g_shownPlace;
unsigned g_shownGen = 0;
bool g_hudVisible = false;
unsigned g_hudOpenGen = 0;  // copie de g_visible / g_wantOpenGen lue d'un bloc
bool g_drawLogged = false;

void VISE_CALL onHud(void*, const vise_draw_api_v1* draw) {
    if (!draw) return;
    const int vw = int(draw->viewport_width), vh = int(draw->viewport_height);
    if (vw != g_vw || vh != g_vh) {
        g_vw = vw;
        g_vh = vh;
        g_cv.notify_one();
    }
    const sc::Ms now = nowMs();
    if (!g_bridgeOk && g_bridgeRetry.due(now)) {
        using GetBridge = int(VISE_CALL*)(void*, uint32_t);
        const auto get = coreFn<GetBridge>("vise_core_get_ui_bridge");
        g_bridge = {};
        g_bridge.size = sizeof(g_bridge);
        g_bridgeOk = get && get(&g_bridge, sizeof(g_bridge)) && SC_HAS(g_bridge, create_canvas) &&
                     SC_HAS(g_bridge, update_canvas) && SC_HAS(g_bridge, draw_canvas);
        if (g_bridgeOk) {
            logf(VISE_LOG_INFO, "pont d'affichage VISE : OK (taille %u, essai %u)", g_bridge.size,
                 g_bridgeRetry.failures() + 1);
            g_bridgeRetry.ok();
        } else {
            if (g_bridgeRetry.failures() == 0)  // un seul message, pas un par essai
                logf(VISE_LOG_WARN, "pont d'affichage VISE indisponible, nouvel essai toutes les %u s",
                     unsigned(kBridgeRetryMs / 1000));
            g_bridgeRetry.fail(now);
        }
    }
    if (!g_bridgeOk) return;
    {  // etat partage lu d'un bloc sous g_mx ; verrou deja pris : on garde la copie precedente
        std::unique_lock<std::mutex> lk(g_mx, std::try_to_lock);
        if (lk.owns_lock()) {
            g_hudVisible = g_visible;
            g_hudOpenGen = g_wantOpenGen;
        }
        // g_frame est toujours une image complete (rendue a part puis echangee sous g_mx) : pas de dechirure.
        if (lk.owns_lock() && g_frame.serial != g_uploaded && !g_frame.rgba.empty() && g_uploadRetry.due(now)) {
            const sc::Placement& p = g_frame.place;
            if (!g_canvas || g_canvasW != p.cw || g_canvasH != p.ch) {
                if (g_canvas && SC_HAS(g_bridge, destroy_canvas)) g_bridge.destroy_canvas(g_bridge.ctx, g_canvas);
                g_canvas = g_bridge.create_canvas(g_bridge.ctx, uint32_t(p.cw), uint32_t(p.ch));
                g_canvasW = g_canvas ? p.cw : 0;
                g_canvasH = g_canvas ? p.ch : 0;
                if (g_canvas || g_uploadRetry.failures() == 0)
                    logf(g_canvas ? VISE_LOG_INFO : VISE_LOG_ERROR, "canvas %dx%d : id=%u", p.cw, p.ch, g_canvas);
            }
            if (g_canvas && g_bridge.update_canvas(g_bridge.ctx, g_canvas, g_frame.rgba.data(), g_frame.rgba.size(),
                                                   uint32_t(p.cw) * 4u)) {
                g_shownState = g_frame.state;
                g_shownPlace = p;
                g_shownGen = g_frame.openGen;
                g_uploaded = g_frame.serial;  // marque envoye seulement apres reussite
                if (g_uploadRetry.failures())
                    logf(VISE_LOG_INFO, "envoi de l'image retabli apres %u echec(s)", g_uploadRetry.failures());
                g_uploadRetry.ok();
            } else {
                if (g_uploadRetry.failures() == 0) logf(VISE_LOG_WARN, "envoi de l'image refuse : nouvel essai");
                g_uploadRetry.fail(now);  // 100 ms, 200, 400... jusqu'a 2 s
            }
        }
    }
    // pas d'ancien ecran a la reouverture : on attend le rendu de cette ouverture-ci
    if (!g_hudVisible || !g_canvas || !g_shownState.open || g_shownGen != g_hudOpenGen) return;
    const int ok = g_bridge.draw_canvas(g_bridge.ctx, g_canvas, float(g_shownPlace.x), float(g_shownPlace.y),
                                        float(g_shownPlace.w), float(g_shownPlace.h), 1.f, 1.f, 1.f, 1.f);
    if (!g_drawLogged) {
        g_drawLogged = true;
        logf(ok ? VISE_LOG_INFO : VISE_LOG_ERROR, "panneau Glass : %s (%.0f %.0f %.0f %.0f, image %dx%d)",
             ok ? "OK" : "REFUSE", g_shownPlace.x, g_shownPlace.y, g_shownPlace.w, g_shownPlace.h, vw, vh);
    }
}

// ---------------- fil du jeu (fibre VISE) ----------------
struct GameUi {
    vise_gameui_api_v1 t{};
    bool ok = false;
    bool get() {
        using GetApi = int(VISE_CALL*)(void*, uint32_t);
        const auto f = coreFn<GetApi>("vise_core_get_gameui_api");
        t.size = sizeof(t);
        ok = f && f(&t, sizeof(t)) && t.available && SC_HAS(t, phone_app_add) && SC_HAS(t, phone_app_poll) &&
             SC_HAS(t, phone_is_open) && SC_HAS(t, picture_load);
        return ok;
    }
    void toast(const char* body) {
        uint32_t id = 0;
        const vise_status_t s = SC_HAS(t, notice_show)
                                    ? t.notice_show(t.ctx, VISE_GAMEUI_NOTICE_TOAST, "StreetContacts", body, 0,
                                                    kToastSeconds, nullptr, 0, &id)
                                    : VISE_ERR_UNAVAILABLE;
        logf(VISE_LOG_INFO, "notification \"%s\" (%s)", body, s == VISE_OK ? "affichee" : "refusee");
    }
    bool phoneOpen() {
        int32_t o = 0;
        return t.phone_is_open(t.ctx, &o) == VISE_OK && o != 0;
    }
};

void publish(const sc::App& app, sc::Ms now, bool visible) {
    const sc::ViewState v = sc::snapshotOf(app, now);
    {
        std::lock_guard<std::mutex> lk(g_mx);
        g_visible = visible;  // decision et mise a jour sous le meme verrou
        if (g_wantSet && g_want == v) return;
        if (v.open && (!g_wantSet || !g_want.open)) ++g_wantOpenGen;
        g_want = v;
        g_wantSet = true;
    }
    g_cv.notify_one();
}

void VISE_CALL fiber(void*) {
    if (!g_stop) sc::lot0::diagnose(g_host, &logf);
    sc::Inv inv(g_host);
    GameUi ui;
    for (unsigned tries = 0; !g_stop && !ui.get(); ++tries) {
        if (tries == 0) logf(VISE_LOG_INFO, "interface du jeu indisponible, nouvelle tentative chaque seconde");
        g_host.script_wait(kGameUiRetryMs);
    }
    if (g_stop) return;
    logf(VISE_LOG_INFO, "StreetContacts %s : interface du jeu disponible, natives %s", kVersion,
         inv.ready() ? "OK" : "INDISPONIBLES");

    // contacts
    sc::App app;
    sc::store::Store store(dataDir() + L"\\contacts.json");
    {
        const sc::OpenReport r = sc::openStore(store, app);
        static const char* const what[] = {"aucun fichier", "lu", "RESTAURE depuis .bak", "ILLISIBLE",
                                           "VERSION PLUS RECENTE"};
        logf(VISE_LOG_INFO, "contacts.json : %s, %u/%u contact(s) repris%s", what[int(r.result)], r.loaded, r.inFile,
             r.locked ? " | LECTURE SEULE" : "");
    }
    sc::Saver saver(app.revision());
    bool saveFailed = false, lockedLogged = false;

    // tuile du telephone
    uint64_t icon = 0;
    const vise_status_t ps = ui.t.picture_load(ui.t.ctx, "streetcontacts/icon.png", "streetcontacts_icon", &icon);
    if (ps != VISE_OK || !icon) {
        logf(VISE_LOG_ERROR, "icone non chargee (statut %d) : pas de tuile", int(ps));
        return;
    }
    uint32_t tile = 0;
    const vise_status_t as = ui.t.phone_app_add(ui.t.ctx, "streetcontacts", "StreetContacts", icon, &tile);
    if (!tile || (as != VISE_OK && as != VISE_ERR_UNAVAILABLE)) {
        logf(VISE_LOG_ERROR, "tuile refusee (statut %d)", int(as));
        return;
    }
    logf(VISE_LOG_INFO, "tuile enregistree id=0x%08X (%s)", tile,
         as == VISE_OK ? "posee" : "en attente de l'ouverture du telephone");

    namespace cp = sc::companion;
    const auto homePath = dataDir() + L"\\home.txt";
    cp::FootPort port(inv);
    port.destination=sc::home::load(homePath);
    cp::Bridge meetings(port);
    sc::invite::Inviter invites;      // invitations par message (lot 3), session seulement
    std::optional<int> gameMinute;
    sc::Ms clockDue = 0, pollDue = 0;
    sc::outfit::Capture capture;
    sc::recreate::SpawnVise spawn(inv,capture);
    const bool experimental = g_settings.encounters && inv.ready() && cp::supported(g_host);
    if (g_settings.encounters)
        logf(VISE_LOG_INFO, "[Rencontres] %s", experimental ? "mode experimental" : "build ou natives incompatibles");
    meetings.enable(experimental, nowMs());
    const bool useClock = experimental && sc::clockAvailable(g_host);
    const bool captureEnabled = experimental && g_settings.outfitCapture && capture.enable(g_host);
    const bool spawnEnabled = captureEnabled && g_settings.respawn && spawn.enable(g_host);
    port.vehicles=experimental && g_settings.vehicles && cp::vehicleSupported(g_host);
    if (g_settings.vehicles) logf(VISE_LOG_INFO,"[Suivi] vehicules=%d",int(port.vehicles));
    port.catchUp=spawnEnabled && g_settings.catchUp && cp::catchUpSupported(g_host);
    if (g_settings.catchUp) logf(VISE_LOG_INFO,"[Suivi] rattrapage=%d",int(port.catchUp));
    sc::recreate::Service recreate(spawnEnabled ? &spawn : nullptr);
    if (experimental) logf(VISE_LOG_INFO, "[Identite] capture=%d recreation=%d horloge=%d",
        int(captureEnabled), int(recreate.available()), int(useClock));
    std::string candidate;
    sc::Ms expires = 0, nextStep = 0;
    sc::PhotoWatch photo;
    sc::Every aimEvery{kAimEveryMs};
    sc::RecentPerson recent;
    sc::Confirm confirm;
    std::string reconnectId;
    auto samplePhoto = [&](const sc::Seen& who) {
        sc::Contact current;
        current.ref = who.ref;
        current.model = who.model;
        return sc::captureAppearance(g_host, inv, current);
    };
    uint64_t shutter = 0, retryTime = 0, retryAfter = 0;
    std::string retryId;
    long long met = 0;
    sc::Ms replyAt = 0, ignoreUntil = 0;
    auto sound = [](const char* name) { g_sound.play(name, nowMs()); };
    sc::Ref lastRef{};
    int lastClass = -1;
    sc::Seen lastSeen{};
    bool prevPhone = false;
    unsigned launches = 0;
    sc::Pad pad;
    bool holdBlock = false;  // apres fermeture : on coupe encore tant qu'un bouton est tenu
    int padMode = -2;        // journal : -1 actions du jeu, 1 XInput

    while (!g_stop) {
        const sc::Ms now = nowMs();
        const unsigned keys = g_keys.exchange(0);
        const bool phone = ui.phoneOpen();
        if (phone != prevPhone) {
            prevPhone = phone;
            if (app.open) {
                ignoreUntil = now + kIgnoreAfterPhoneMs;
                logf(VISE_LOG_INFO, "telephone %s, application toujours ouverte", phone ? "ouvert" : "range");
            }
        }

        // ouverture depuis la tuile
        uint32_t opened = 0;
        if (ui.t.phone_app_poll(ui.t.ctx, tile, &opened) == VISE_OK && opened == tile) {
            ++launches;
            sound("open");
            ignoreUntil = now + kIgnoreAfterOpenMs;
            confirm.cancel();
            if (!app.open) app.toggle();
            {
                const int x = pad.readXInput();
                pad.sync(x >= 0 ? unsigned(x) : sc::Pad::readGame(inv));
            }
            logf(VISE_LOG_INFO, "ouverture #%u (telephone ouvert=%d, images %s)", launches, phone ? 1 : 0,
                 g_assetsOk ? "OK" : (g_assetsFailed ? "MANQUANTES" : "en chargement"));
        }

        // manette : lecture + blocage du jeu tant que l'application est ouverte
        unsigned padKeys = 0;
        if (app.open || holdBlock) {
            const int x = pad.readXInput();
            const unsigned held = x >= 0 ? unsigned(x) : sc::Pad::readGame(inv);
            const int mode = x >= 0 ? 1 : -1;
            if (mode != padMode) {
                padMode = mode;
                logf(VISE_LOG_INFO, "manette : %s",
                     mode > 0 ? "XInput (le telephone du jeu est aussi coupe)" : "actions du jeu");
            }
            sc::Pad::block(inv, x >= 0);
            const unsigned e = pad.edges(held);
            if (app.open) {
                if (e & sc::PUp) padKeys |= kUp;
                if (e & sc::PDown) padKeys |= kDown;
                if (e & sc::PAccept) padKeys |= kEnter;
                if (e & sc::PBack) padKeys |= kBack;
                if (e & sc::PLeft) padKeys |= kLeft;
                if (e & sc::PRight) padKeys |= kRight;
            }
            holdBlock = !app.open && held != 0;
        }
        const unsigned allKeys = keys | padKeys;

        const bool wasDetail = app.open && app.screen == sc::Screen::Detail;
        const unsigned priorRow = app.sel;
        // navigation
        if (replyAt && now >= replyAt) {
            sound("reply");
            replyAt = 0;
        }
        if (app.open && now >= ignoreUntil) {
            app.tick(now);  // la confirmation de suppression expire
            if (allKeys & (kUp | kDown | kEnter | kBack | kLeft | kRight))
                sound((allKeys & kEnter) ? "select" : "tick");
            if (allKeys & kLeft) app.press(sc::Key::Left, now);
            if (allKeys & kRight) app.press(sc::Key::Right, now);
            if (allKeys & kUp) app.press(sc::Key::Up, now);
            if (allKeys & kDown) app.press(sc::Key::Down, now);
            if (allKeys & kEnter) app.press(sc::Key::Enter, now);
            if (allKeys & kBack) {
                app.press(sc::Key::Back, now);
                if (!app.open) holdBlock = true;
            }
        }

        // Une lecture a l'ouverture / au changement de fiche, jamais de reservation.
        if (app.open && app.screen == sc::Screen::Detail && app.sel < app.count() &&
            (!wasDetail || priorRow != app.sel) && inv.ready()) {
            const auto result = sc::inspectContact(
                app.at(app.sel), [&](const sc::Ref& ref, sc::Seen& seen) { return sc::classify(inv, ref, seen) == 1; },
                [&](const sc::Ref& ref) { return sc::distanceTo(inv, ref); });
            logf(VISE_LOG_INFO, "[Lot0] fiche : %s", sc::matchLabel(result));
        }

        // F2 apres une photo valide
        if ((keys & kReconnect) && !app.readOnly && confirm.armed(now) && !reconnectId.empty()) {
            sc::Seen who{};
            const bool ok = confirm.take(now, who) && meetings.state().enabled() &&
                meetings.state().phase() == cp::Phase::Idle && port.worldReady() &&
                sc::reconnect(app, reconnectId, who.ref, who.model, samplePhoto(who));
            if (ok) {
                candidate = reconnectId;
                expires = now + 30000;
                sound("select");
            }
            ui.toast(sc::tr(ok ? "reconnect.ok" : "reconnect.failed").c_str());
            reconnectId.clear();
        } else if ((keys & kF2) && !app.readOnly && confirm.armed(now)) {
            sc::Seen who{};
            confirm.take(now, who);
            const int r = app.add(who.ref, who.model, sc::newId(), met);
            std::string msg;
            if (r >= 0) {
                sc::nameNew(app, unsigned(r));
                if (experimental && port.worldReady()) {
                    auto& added = app.edit(unsigned(r));
                    added.meet.appearance = sc::captureAppearance(g_host, inv, added);
                    if (captureEnabled) {
                        added.meet.outfitKey = capture.sample(inv, added);
                        logf(VISE_LOG_INFO, "[Identite] cle complete=%d", int(added.meet.outfitKey.valid()));
                    }
                    logf(VISE_LOG_INFO, "[Apparence] tenue=%u empreinte=%u",
                         unsigned(added.meet.appearance.outfit != 0), unsigned(added.meet.appearance.visual != 0));
                }
                auto& c = app.edit(unsigned(r));
                if (experimental) {
                    candidate = c.id;
                    expires = now + 30000;
                }
                if (sc::copyPhoto(dataDir(), shutter, c.id))
                    c.portrait = c.id + ".jpg";
                else {
                    retryId = c.id;
                    retryTime = shutter;
                    retryAfter = now + kPortraitRetryMs;
                }
                logf(VISE_LOG_INFO, "portrait %s", c.portrait.empty() ? "indisponible" : "OK");
                sound("select");
                msg = sc::trf("toast.added", app.at(unsigned(r)).name.c_str());
            } else
                msg = r == -1 ? sc::tr("toast.duplicate") : sc::trf("toast.full", sc::App::kMax);
            ui.toast(msg.c_str());
            logf(VISE_LOG_INFO, "contact %d | modele=%016llX", r, static_cast<unsigned long long>(who.model));
        }

        // enregistrement
        if (!retryId.empty() && now >= retryAfter) {
            for (unsigned i = 0; i < app.count(); i++) {
                auto& c = app.edit(i);
                if (c.id == retryId && c.portrait.empty() && sc::copyPhoto(dataDir(), retryTime, c.id)) {
                    c.portrait = c.id + ".jpg";
                    app.touch();
                    logf(VISE_LOG_INFO, "portrait recupere");
                }
            }
            retryId.clear();
        }
        unsigned sentIndex = 0;
        if (app.takeSend(sentIndex)) {
            sc::recordSend(app, sentIndex, sc::unixNow(), sc::tr("message.me"), sc::tr("message.her"));
            replyAt = now + sc::App::kReplyDelay;
        }
        switch (saver.step(now, app, store)) {
        case sc::Saver::Step::Saved:
            if (saveFailed) ui.toast(sc::tr("toast.save.restored").c_str());
            saveFailed = false;
            break;
        case sc::Saver::Step::Failed:
            if (!saveFailed) ui.toast(sc::tr("toast.save.failed").c_str());
            saveFailed = true;
            logf(VISE_LOG_WARN, "echec d'enregistrement de contacts.json");
            break;
        case sc::Saver::Step::Locked:
            if (!lockedLogged) {
                logf(VISE_LOG_WARN, "changement non enregistre : lecture seule");
                lockedLogged = true;
            }
            break;
        default:
            break;
        }

        // photo (lecture seule)
        const bool newPhoto = photo.tick(inv, now);
        if (!newPhoto && photo.phoneOut() && aimEvery.due(now)) {
            if (const auto ref = sc::aimRead(inv)) {
                if (lastClass < 0 || !(*ref == lastRef)) {
                    lastRef = *ref;
                    lastClass = sc::classify(inv, *ref, lastSeen);
                }
                if (lastClass == 1) recent.see(lastSeen, now);
            }
        }
        if (!photo.phoneOut() && !newPhoto) {
            recent.clear();
            lastClass = -1;
        }
        if (newPhoto) {
            confirm.cancel();
            reconnectId.clear();
            sc::Seen who{};
            sc::Ms age = 0;
            const sc::Ms held = recent.held();
            double dist = -1.0;
            bool ok = recent.recent(now, kRecentPersonMs, who, age) && who.female;
            if (ok) {
                dist = sc::distanceTo(inv, who.ref);
                ok = sc::isPortrait(dist, held);
            }
            recent.clear();
            if (ok && !app.readOnly && !app.open) {
                shutter = sc::wall();
                met = sc::unixNow();
                confirm.arm(who, now);
                std::string prompt = sc::tr("toast.photo.ready");
                if (experimental && meetings.state().enabled() && meetings.state().phase() == cp::Phase::Idle &&
                    port.worldReady()) {
                    if (const auto i = sc::reconnectIndex(app, who.ref, who.model, samplePhoto(who))) {
                        reconnectId = app.at(*i).id;
                        prompt = sc::trf("reconnect.prompt", app.at(*i).name.c_str());
                    }
                }
                ui.toast(prompt.c_str());
            }
            logf(VISE_LOG_INFO, "photo femme=%d dist=%.2f tenue=%llu ms -> %s", who.female ? 1 : 0, dist,
                 static_cast<unsigned long long>(held), ok ? "confirmation proposee" : "ignoree");
        }

        if (experimental) {
            if (keys & (kSetHome | kCheckHome)) {
                auto homeAction = [&]() -> std::string {
                    if (!port.worldReady()) return sc::tr("home.unavailable");
                    const auto player = sc::me(inv);
                    if (!player.valid() || sc::askBool(inv,sc::nid::IsDead,player)!=0)
                        return sc::tr("home.unavailable");
                    const auto v = inv.try_call<vise::Vec3>(sc::nid::Coords,player,false);
                    if (!v || !sc::home::Point{v->x,v->y,v->z}.valid()) return sc::tr("home.unavailable");
                    const sc::home::Point here{v->x,v->y,v->z};
                    if (keys & kCheckHome) {
                        auto home = sc::home::load(homePath);
                        return home ? sc::trf("home.distance",double(home->distance(here))) : sc::tr("home.missing");
                    }
                    if (app.readOnly || recreate.busy() || recreate.draining() || !invites.activeContact().empty() ||
                        meetings.state().phase()!=cp::Phase::Idle ||
                        sc::askBool(inv,cp::vn::PED::IS_PED_ON_FOOT,player)!=1 ||
                        sc::askBool(inv,cp::vn::ENTITY::IS_ENTITY_IN_AIR,player)!=0)
                        return sc::tr("home.unavailable");
                    if (!sc::home::save(homePath,here)) return sc::tr("home.failed");
                    port.destination=here;
                    return sc::tr("home.saved");
                };
                ui.toast(homeAction().c_str());
            }
            if (now >= expires) candidate.clear();
            if (recreate.draining() && now >= pollDue) {
                pollDue = now + 250;
                recreate.drain(port.worldReady());
                if (recreate.faulted()) logf(VISE_LOG_WARN, "[Identite] nettoyage incertain, recreation suspendue");
            }
            if (useClock && now >= clockDue) {
                clockDue = now + 500;
                gameMinute = port.worldReady() ? sc::gameMinuteOfDay(inv) : std::nullopt;
            }
            auto indexOf = [&](const std::string& id) -> int {
                for (unsigned i = 0; i < app.count(); ++i)
                    if (app.at(i).id == id) return int(i);
                return -1;
            };
            auto nameOf = [&](const std::string& id) {
                const int i = indexOf(id);
                return i < 0 ? std::string{} : app.at(unsigned(i)).name;
            };
            const bool busy = meetings.state().phase() != cp::Phase::Idle;
            // C4 : double appui silencieux, rencontre en cours et fonction coupee expliquees.
            auto explain = [&](cp::Answer a) {
                if (a == cp::Answer::Accepted || a == cp::Answer::NoOp) return;
                if (a == cp::Answer::Busy) {
                    const auto other = nameOf(meetings.state().activeContact().empty()
                                                  ? invites.activeContact()
                                                  : meetings.state().activeContact());
                    ui.toast(sc::trf("meet.busy", other.c_str()).c_str());
                } else
                    ui.toast(sc::tr(a == cp::Answer::Disabled ? "meet.disabled" : "meet.failed").c_str());
            };
            bool input = app.pending.has_value();
            if (input) {
                if (app.pending->kind == cp::IntentKind::Start && candidate != app.pending->contactId)
                    ui.toast(sc::tr("meet.failed").c_str());
                else
                    explain(meetings.request(*app.pending, now));
                app.pending.reset();
            }
            // invitations : demande de l'application, reponse differee, revalidation avant Start
            if (!invites.activeContact().empty() && indexOf(invites.activeContact()) < 0)
                invites.contactRemoved(invites.activeContact());
            if (app.inviteAsk) {
                const auto ask = std::move(*app.inviteAsk);
                app.inviteAsk.reset();
                using IA = sc::invite::Answer;
                const IA a = ask.cancel ? invites.cancel(ask.id, now)
                                        : invites.invite(ask.id, now, meetings.state().enabled(), app.readOnly,
                                                         meetings.state().phase()!=cp::Phase::Idle || recreate.busy(),
                                                         ask.inMinutes, gameMinute, ask.home);
                if (a==IA::Accepted && !ask.cancel) app.invitationAccepted(ask.id,now);
                if (a == IA::Busy)
                    explain(cp::Answer::Busy);
                else if (a == IA::Disabled)
                    explain(cp::Answer::Disabled);
                else if (a != IA::Accepted && a != IA::NoOp)
                    ui.toast(sc::tr(a == IA::ReadOnly ? "meet.readonly" : a == IA::NoClock ? "meet.noclock"
                                                                                          : "meet.failed")
                                 .c_str());
            }
            {
                sc::invite::Eligibility ok;
                const auto& id = invites.activeContact();
                const int i = id.empty() ? -1 : indexOf(id);
                if (i >= 0 && meetings.state().enabled() && !app.readOnly && !busy) {
                    const auto& c = app.at(unsigned(i));
                    ok.later = c.ref.a || c.ref.b;  // reference de la session (photo ou rattachement Maj+F2)
                    ok.now = ok.later && candidate == id;
                    if (recreate.eligible(c)) ok.now = ok.later = true;
                }
                invites.tick(now, ok, gameMinute);
                for (const auto& intent : invites.takeIntents()) {
                    const int row = indexOf(intent.contactId);
                    if (intent.kind == cp::IntentKind::End && recreate.busy() && !recreate.attached() &&
                        recreate.contact() == intent.contactId) {
                        recreate.close(app);
                        continue;
                    }
                    if (intent.kind==cp::IntentKind::Start && intent.mode==cp::Mode::HomeMeet)
                        port.destination=sc::home::load(homePath);
                    if (intent.kind==cp::IntentKind::Start && intent.mode==cp::Mode::HomeMeet && !port.atHome()) {
                        invites.startAnswered(intent.contactId,cp::Answer::NotReady,now);
                        ui.toast(sc::tr("home.required").c_str());
                        continue;
                    }
                    if (intent.kind == cp::IntentKind::Start && row >= 0 && app.at(unsigned(row)).persisted) {
                        if (!recreate.begin(app.at(unsigned(row)), now, port.worldReady()))
                            invites.startAnswered(intent.contactId, cp::Answer::NotReady, now);
                        continue;
                    }
                    const auto a = meetings.request(intent, now);
                    if (intent.kind == cp::IntentKind::Start) invites.startAnswered(intent.contactId, a, now);
                    input = true;
                }
            }
            if (recreate.busy() && !recreate.attached()) {
                const auto pendingId = recreate.contact();
                if (invites.activeContact() != pendingId || !meetings.state().enabled()) {
                    recreate.close(app);
                } else if (now >= pollDue) {
                    pollDue = now + 250;
                    const auto result = recreate.tick(app, now, invites.atHome() ? port.atHome() : port.worldReady());
                    if (result == sc::recreate::Progress::Ready) {
                        const auto reply = meetings.request({cp::IntentKind::Start, pendingId, invites.atHome() ? cp::Mode::HomeMeet : cp::Mode::JoinMe}, now);
                        invites.startAnswered(pendingId, reply, now);
                        if (reply != cp::Answer::Accepted) recreate.close(app);
                        input = true;
                    } else if (result == sc::recreate::Progress::Failed) {
                        logf(VISE_LOG_WARN, "[Identite] creation refusee, non confirmee ou expiree");
                        invites.startAnswered(pendingId, cp::Answer::NotReady, now);
                    }
                }
            }
            if (input || (meetings.state().phase() != cp::Phase::Idle && now >= nextStep)) {
                port.now = now;
                nextStep = now + 250;
                for (const auto& event : meetings.step(app, now)) {
                    using Kind = cp::EventKind;
                    const char* key = nullptr;
                    switch (event.kind) {
                    case Kind::OnTheWay: key = "meet.coming"; candidate.clear(); break;
                    case Kind::WithYou: key = invites.atHome() ? "home.here" : "meet.near"; break;
                    case Kind::Failed: key = "meet.failed"; break;
                    case Kind::Ended: key = "meet.ended"; break;
                    default: break;
                    }
                    if (key) ui.toast(sc::tr(key).c_str());
                    logf(VISE_LOG_INFO, "[Rencontres] evenement=%u raison=%u", unsigned(event.kind), unsigned(event.reason));
                    invites.onEvent(event, now);
                }
                if (meetings.state().phase() == cp::Phase::Idle) {
                    port.reset();
                    if (recreate.attached()) recreate.close(app);
                }
            }
            // messages de l'invitation : traduits au moment de l'ajout, puis conserves tels quels
            for (const auto& line : invites.takeLines()) {
                const int i = indexOf(line.contactId);
                if (i < 0 || app.readOnly) continue;
                const std::string text = line.minute >= 0 ? sc::trf(line.key, sc::gameClock(line.minute).c_str())
                                                          : sc::tr(line.key);
                app.edit(unsigned(i)).messages.push_back({line.mine, text, sc::unixNow()});
                app.touch();
                if (!line.mine) sound("reply");
            }
            app.syncMeeting(candidate, meetings.state(), recreate.available() && !recreate.busy());
            app.syncInvite(invites, meetings.state().enabled(), gameMinute, port.destination.has_value());
        }
        app.tick(now);
        publish(app, now, app.open);
        g_host.script_wait(0);
    }
    if (experimental && !meetings.shutdown(nowMs())) logf(VISE_LOG_WARN, "[Rencontres] fermeture incomplete");
    recreate.close(app);
    if (recreate.draining()) recreate.drain(port.worldReady());
    if (recreate.draining() || recreate.faulted())
        logf(VISE_LOG_WARN, "[Identite] nettoyage non confirme a la fermeture");
    if (ui.t.phone_app_remove) ui.t.phone_app_remove(ui.t.ctx, tile);
}
}  // namespace

VISE_PLUGIN_ENTRY(const vise_host_api_v1* host, vise_plugin_info_v1* info) {
    g_host = vise::Host(host);
    if (const vise_status_t s = g_host.check(); s != VISE_OK) return s;
    vise::fill_info(info, "StreetContacts", kVersion, "StreetContacts");
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       reinterpret_cast<LPCWSTR>(&onKey), &g_module);
    if (!g_host.has_fibers() || !g_host.has_overlay_draw() || !g_host.has_keyboard()) {
        g_host.log(VISE_LOG_ERROR,
                   std::string(sc::kLogTag) + "VISE sans fibres, overlay ou clavier : StreetContacts desactive");
        return VISE_OK;
    }
    // reglages et langue : lus une fois, avant tout fil (lecture seule ensuite)
    CreateDirectoryW(dataDir().c_str(), nullptr);
    bool created = false;
    g_settings = sc::loadSettings(dataDir() + L"\\settings.ini", &created);
    const std::string lang = sc::loc::choose(g_settings.lang, GetUserDefaultUILanguage());
    std::vector<std::string> rejected;
    const bool translated =
        lang != "fr" && sc::loc::ui().loadFile(dataDir() + L"\\lang\\" + sc::utf16(lang) + L".lang", &rejected);
    logf(VISE_LOG_INFO, "reglages%s : langue %s (%s), volume %d%s", created ? " crees" : "", lang.c_str(),
         lang == "fr" ? "integree"
         : translated ? "fichier lang"
                      : "fichier absent, francais",
         g_settings.volume, g_settings.mute ? ", muet" : "");
    for (const std::string& k : rejected) logf(VISE_LOG_WARN, "traduction refusee (%s) : francais conserve", k.c_str());
    g_sound.load(dataDir() + L"\\glass", g_settings.volume, g_settings.mute,
                 [](bool warning, const char* text) { logf(warning ? VISE_LOG_WARN : VISE_LOG_INFO, "%s", text); });
    g_stop = false;
    g_render = std::thread(renderLoop);
    g_host.register_hud(&onHud, nullptr, &g_hud);
    g_host.register_key(&onKey, nullptr, &g_key);
    g_host.register_script(&fiber, nullptr, &g_fiber);
    g_host.log(VISE_LOG_INFO, std::string(sc::kLogTag) + "StreetContacts " + kVersion + " charge");
    return VISE_OK;
}

VISE_PLUGIN_SHUTDOWN(const vise_host_api_v1* host) {
    vise::Host h(host);
    g_stop = true;
    {
        std::lock_guard<std::mutex> lk(g_mx);
        g_visible = false;
    }
    g_cv.notify_all();
    if (vise_handle_valid(g_key)) h.unregister_key(g_key);
    if (vise_handle_valid(g_hud)) h.unregister_hud(g_hud);
    if (vise_handle_valid(g_fiber)) h.unregister_script(g_fiber);
    if (g_render.joinable()) g_render.join();
}
