// Tests hors jeu de la sauvegarde 4.1 (les 8 cas demandes par Astra + controles du format).
#include "../src/Persist.hpp"
#include "../src/Home.hpp"
#include "../src/Reconnect.hpp"
#include <iostream>
#define CHECK(x)                                                                                                       \
    do {                                                                                                               \
        if (!(x)) {                                                                                                    \
            std::cerr << "Failure line " << __LINE__ << ": " #x "\n";                                                  \
            return 1;                                                                                                  \
        }                                                                                                              \
    } while (false)
using namespace sc;
namespace {
std::wstring g_dir;
std::wstring fresh(const wchar_t* name) {
    const std::wstring d = g_dir + L"\\" + name;
    CreateDirectoryW(d.c_str(), nullptr);
    for (const wchar_t* ext : {L"", L".bak", L".tmp", L".corrupt"}) DeleteFileW((d + L"\\contacts.json" + ext).c_str());
    return d + L"\\contacts.json";
}
bool writeRaw(const std::wstring& p, const std::string& s) {
    FILE* f = nullptr;
    if (_wfopen_s(&f, p.c_str(), L"wb") || !f) return false;
    std::fwrite(s.data(), 1, s.size(), f);
    std::fclose(f);
    return true;
}
App appWithTwo() {
    App a;
    a.add({1, 2}, 0x57703B892E19BFB7ull, "sc-a", 1765700000);
    a.add({1, 3}, 0xF6D07DE836D2458Bull, "sc-b", 1765700100);
    nameNew(a, 0);
    nameNew(a, 1);
    return a;
}
}  // namespace
int main() {
    wchar_t tmp[MAX_PATH];
    GetTempPathW(MAX_PATH, tmp);
    g_dir = std::wstring(tmp) + L"sc41_tests_" + std::to_wstring(GetCurrentProcessId()) + L"_" +
            std::to_wstring(std::chrono::steady_clock::now().time_since_epoch().count());
    CreateDirectoryW(g_dir.c_str(), nullptr);

    {
        const auto path=g_dir+L"\\home.txt";
        const home::Point first{1.2345678f,-123.456f,44},second{3,4,0};
        CHECK(!home::load(path) && home::save(path,first) && home::load(path)==first);
        CHECK(!home::save(path,{NAN,0,1}) && !home::save(path,{0,0,0}) && home::load(path)==first);
        CHECK(home::save(path,second) && home::load(path)==second && second.distance({0,0,0})==5);
        for(auto text:{"SC_HOME_1 1 2 3","SC_HOME_2 1 2 3\n","SC_HOME_1 1 2 3 x\n","SC_HOME_1 1 2 20000\n"})
            CHECK(writeRaw(path,text) && !home::load(path));
        DeleteFileW(path.c_str());
    }
    // Reload two contacts sharing a model. Only immutable hints survive.
    {
        const auto p = fresh(L"appearance");
        store::Store disk(p);
        App original = appWithTwo();
        original.edit(1).model = original.at(0).model;
        const Appearance outfit{0xF1234567u, 0x80000001u};
        original.edit(0).meet.appearance = outfit;
        original.edit(1).meet.appearance = {0, 0x1234};
        original.edit(0).portrait = "sc-a.jpg";
        recordSend(original, 0, 100);
        CHECK(disk.save(toData(original)));
        std::string raw;
        CHECK(store::readFile(p, raw));
        CHECK(raw.find("0xF123456780000001") != std::string::npos);
        CHECK(raw.find("\"ref\"") == std::string::npos);
        store::Data parsed;
        App reloaded;
        CHECK(disk.load(parsed) == store::LoadResult::Ok && fromData(reloaded, parsed) == 2);
        CHECK(reloaded.at(0).meet.appearance == outfit);
        CHECK(reloaded.at(0).ref == Ref{} && reloaded.at(0).persisted);
        CHECK(reloaded.at(0).messages.size() == 2 && reloaded.at(0).portrait == "sc-a.jpg");
        CHECK(!outfit.matches(reloaded.at(1).meet.appearance));
        CHECK(reloaded.at(1).meet.appearance.matches({5, 0x1234}));
        CHECK(!Appearance{}.matches({5, 0x1234}));
        CHECK(!outfit.matches({outfit.outfit, 0}));
        CHECK(store::toJson(toData(reloaded)) == raw);
        const Ref current{901, 88};
        const Word model = reloaded.at(0).model;
        CHECK(reconnectIndex(reloaded, current, model, outfit) == 0u);
        CHECK(!reconnectIndex(reloaded, current, model, {0, outfit.visual}));
        CHECK(!reconnectIndex(reloaded, current, model + 1, outfit));
        CHECK(!reconnect(reloaded, "sc-b", current, model, outfit));
        CHECK(!reconnect(reloaded, "sc-a", current, model, {1, outfit.visual}));
        auto ambiguous = reloaded;
        ambiguous.edit(1).meet.appearance = outfit;
        CHECK(!reconnectIndex(ambiguous, current, model, outfit));
        reloaded.readOnly = true;
        CHECK(!reconnect(reloaded, "sc-a", current, model, outfit));
        reloaded.readOnly = false;
        const auto revision = reloaded.revision();
        CHECK(reconnect(reloaded, "sc-a", current, model, outfit));
        CHECK(!reloaded.at(0).persisted && reloaded.at(0).ref == current);
        CHECK(!reconnect(reloaded, "sc-a", current, model, outfit));
        CHECK(reloaded.revision() == revision && store::toJson(toData(reloaded)) == raw);
        App next;
        CHECK(fromData(next, toData(reloaded)) == 2 && next.at(0).ref == Ref{} && next.at(0).persisted);
        CHECK(store::toJson(toData(appWithTwo())).find("appearance_") == std::string::npos);
        raw[raw.find("0xF123456780000001") + 2] = 'Z';
        CHECK(!store::Parser(raw).parse(parsed));
    }
    // 1) premier contact : fichier absent -> Empty, puis creation
    {
        const auto p = fresh(L"t1");
        store::Store s(p);
        store::Data d;
        CHECK(s.load(d) == store::LoadResult::Empty && d.contacts.empty());
        App a;
        a.add({1, 2}, 42, newId(), unixNow());
        CHECK(s.save(toData(a)) && store::exists(p) && !store::exists(p + L".bak") && !store::exists(p + L".tmp"));
        CHECK(a.at(0).id.rfind("sc-", 0) == 0 && a.at(0).id.size() == 23);
    }
    // 2) fermeture et rechargement ; 7) cles 64 bits exactes ; aucune reference Entity ecrite
    {
        const auto p = fresh(L"t2");
        store::Store s(p);
        App a = appWithTwo();
        CHECK(s.save(toData(a)));
        std::string raw;
        CHECK(store::readFile(p, raw));
        CHECK(raw.find("0x57703B892E19BFB7") != std::string::npos &&
              raw.find("0xF6D07DE836D2458B") != std::string::npos);
        CHECK(raw.find("\"ref\"") == std::string::npos);
        store::Store s2(p);
        store::Data d;
        App b;
        CHECK(s2.load(d) == store::LoadResult::Ok && fromData(b, d) == 2);
        CHECK(b.at(0).model == 0x57703B892E19BFB7ull && b.at(1).model == 0xF6D07DE836D2458Bull);
        CHECK(b.at(0).id == "sc-a" && b.at(1).metAt == 1765700100 && b.at(1).look == 1 && b.at(0).persisted);
        CHECK(b.at(0).ref == Ref{});
        CHECK(d.contacts[0].name == "Maya" && d.contacts[0].phone == "+1 305-555-0142" &&
              d.contacts[0].portrait.empty());
    }
    // 3) conversations conservees (et texte d'une version future conserve tel quel)
    {
        const auto p = fresh(L"t3");
        store::Store s(p);
        App a = appWithTwo();
        a.toggle();
        a.press(Key::Down, 0);
        a.press(Key::Enter, 0);
        a.press(Key::Enter, 0);
        a.press(Key::Enter, 1000);
        unsigned i = 99;
        CHECK(a.takeSend(i) && i == 1);
        recordSend(a, i, 1765700500);
        a.edit(1).messages.push_back({false, "Tu es libre samedi ?", 1765700600});
        CHECK(s.save(toData(a)));
        store::Data d;
        App b;
        CHECK(store::Store(p).load(d) == store::LoadResult::Ok && fromData(b, d) == 2);
        CHECK(b.at(1).sent && b.at(1).messages.size() == 3 && b.at(0).messages.empty() && !b.at(0).sent);
        CHECK(b.at(1).messages[0].mine && b.at(1).messages[0].at == 1765700500 && !b.at(1).messages[1].mine);
        CHECK(b.at(1).messages[2].text == "Tu es libre samedi ?" && b.replied(1, 10000));
    }
    // 4) suppression definitive
    {
        const auto p = fresh(L"t4");
        store::Store s(p);
        App a = appWithTwo();
        CHECK(s.save(toData(a)));
        const unsigned rev = a.revision();
        a.toggle();
        a.press(Key::Enter, 0);
        a.press(Key::Down, 0);
        a.press(Key::Enter, 0);
        a.press(Key::Enter, 0);
        CHECK(a.count() == 1 && a.revision() != rev);
        CHECK(s.save(toData(a)));
        store::Data d;
        App b;
        CHECK(store::Store(p).load(d) == store::LoadResult::Ok && fromData(b, d) == 1);
        CHECK(b.at(0).id == "sc-b");
    }
    // 5) corruption : principal illisible -> .bak ; puis les deux illisibles -> bloque et fichiers preserves
    {
        const auto p = fresh(L"t5");
        store::Store s(p);
        App a = appWithTwo();
        CHECK(s.save(toData(a)));  // contenu A
        a.add({1, 4}, 7, "sc-c", 1);
        CHECK(s.save(toData(a)));                                              // contenu B, .bak = A
        CHECK(writeRaw(p, "{\"format\": 1, \"contacts\": [ {\"id\": \"x\""));  // principal tronque
        store::Data d;
        App b;
        store::Store s2(p);
        CHECK(s2.load(d) == store::LoadResult::RestoredFromBackup && fromData(b, d) == 2);
        CHECK(store::exists(p + L".corrupt") && !store::exists(p) && !s2.locked());
        CHECK(s2.save(toData(b)) && store::exists(p));  // le .bak sain n'est pas ecrase par le corrompu
        std::string bak;
        CHECK(store::readFile(p + L".bak", bak) && bak.find("sc-a") != std::string::npos);

        const auto q = fresh(L"t5b");
        CHECK(writeRaw(q, "pas du json") && writeRaw(q + L".bak", "{\"contacts\": [ aussi casse"));
        store::Store s3(q);
        store::Data e;
        CHECK(s3.load(e) == store::LoadResult::Unreadable && s3.locked() && e.contacts.empty());
        CHECK(!s3.save(toData(appWithTwo())));
        std::string m1, m2;
        CHECK(store::readFile(q, m1) && m1 == "pas du json" && store::readFile(q + L".bak", m2) &&
              m2.find("aussi casse") != std::string::npos);
        CHECK(!store::exists(q + L".corrupt"));
        // principal illisible + .bak d'une version plus recente : lecture seule (4.1.1), rien n'est deplace
        CHECK(writeRaw(q + L".bak", "{\"format\": 99, \"contacts\": []}"));
        store::Store s4(q);
        CHECK(s4.load(e) == store::LoadResult::Newer && s4.locked() && store::exists(q) &&
              !store::exists(q + L".corrupt"));
    }
    // 6) caracteres accentues et echappements
    {
        const auto p = fresh(L"t6");
        store::Store s(p);
        App a = appWithTwo();
        a.edit(0).messages.push_back({true, "C'était génial, à bientôt Chloé ! \"ok\" \\ \t ligne\nsuite", 5});
        CHECK(s.save(toData(a)));
        store::Data d;
        CHECK(store::Store(p).load(d) == store::LoadResult::Ok);
        CHECK(d.contacts[0].messages[0].text == "C'était génial, à bientôt Chloé ! \"ok\" \\ \t ligne\nsuite");
        CHECK(writeRaw(p, "{\"format\":1,\"contacts\":[{\"id\":\"sc-u\",\"model\":\"0x0000000000000001\",\"name\":"
                          "\"Ch\\u006fl\\u00e9 \\ud83d\\ude00\"}]}"));
        CHECK(store::Store(p).load(d) == store::LoadResult::Ok &&
              d.contacts[0].name == "Chol\xC3\xA9 \xF0\x9F\x98\x80");
    }
    // 8) interruption pendant l'ecriture : .tmp partiel laisse sur le disque
    {
        const auto p = fresh(L"t8");
        store::Store s(p);
        App a = appWithTwo();
        CHECK(s.save(toData(a)));
        CHECK(
            writeRaw(p + L".tmp", "{\"format\": 1, \"contacts\": [ {\"id\""));  // ecriture coupee avant le remplacement
        store::Data d;
        App b;
        CHECK(store::Store(p).load(d) == store::LoadResult::Ok && fromData(b, d) == 2);  // .tmp ignore
        b.add({9, 9}, 3, "sc-z", 2);
        CHECK(store::Store(p).save(toData(b)));  // le .tmp residuel est ecrase
        CHECK(store::Store(p).load(d) == store::LoadResult::Ok && d.contacts.size() == 3 &&
              !store::exists(p + L".tmp"));
    }
    // format : champs inconnus ignores, version future refusee, cle de modele invalide refusee
    {
        store::Data d;
        CHECK(store::Parser("{\"format\":1,\"futur\":{\"a\":[1,true,null]},\"contacts\":[{\"id\":\"x\",\"model\":"
                            "\"0x00000000000000FF\",\"autre\":\"y\"}]}")
                  .parse(d) &&
              d.contacts[0].model == 0xFF);
        CHECK(!store::Parser("{\"format\":2,\"contacts\":[]}").parse(d));
        CHECK(!store::Parser("{\"format\":1,\"contacts\":[{\"id\":\"x\",\"model\":\"255\"}]}").parse(d));
        CHECK(!store::Parser("{\"format\":1,\"contacts\":[]} reste").parse(d));
        CHECK(!store::Parser("").parse(d));
    }
    // rechargement : un avatar en double est reattribue, aucun contact perdu
    {
        store::Data d;
        d.contacts.resize(2);
        d.contacts[0].id = "a";
        d.contacts[0].look = 3;
        d.contacts[1].id = "b";
        d.contacts[1].look = 3;
        App b;
        CHECK(fromData(b, d) == 2 && b.at(0).look == 3 && b.at(1).look != 3);
    }
    // ===== 4.1.1 : regressions demandees par Astra =====
    // R1) prenom, numero, portrait et champs de rencontre conserves tels quels (independants de l'avatar)
    {
        const auto p = fresh(L"r1");
        store::Store s(p);
        App a = appWithTwo();
        a.edit(0).name = "Chloé-Marie";
        a.edit(0).phone = "+33 6 00 00 00 00";
        a.edit(0).portrait = "portraits/sc-a.png";
        a.edit(0).meet.place = "Ocean Drive";
        a.edit(0).meet.hasPos = true;
        a.edit(0).meet.x = -1154.6312255859375;
        a.edit(0).meet.y = 2855.78;
        a.edit(0).meet.z = 11.4;
        a.edit(0).meet.gameDate = "2026-05-02 21:14";
        CHECK(s.save(toData(a)));
        store::Data d;
        App b;
        CHECK(store::Store(p).load(d) == store::LoadResult::Ok && fromData(b, d) == 2);
        const Contact& c = b.at(0);
        CHECK(c.name == "Chloé-Marie" && c.phone == "+33 6 00 00 00 00" && c.portrait == "portraits/sc-a.png");
        CHECK(c.meet.place == "Ocean Drive" && c.meet.hasPos && c.meet.x == -1154.6312255859375 &&
              c.meet.y == 2855.78 && c.meet.z == 11.4);
        CHECK(c.meet.gameDate == "2026-05-02 21:14" && !b.at(1).meet.hasPos && b.at(1).name == "Jade");
        CHECK(store::Store(p).save(toData(b)));  // aller-retour complet : rien ne se perd
        App e;
        CHECK(store::Store(p).load(d) == store::LoadResult::Ok && fromData(e, d) == 2 &&
              e.at(0).name == "Chloé-Marie" && e.at(0).meet.x == -1154.6312255859375);
        CHECK(!store::Parser(
                   "{\"format\":1,\"contacts\":[{\"id\":\"x\",\"model\":\"0x0000000000000001\",\"pos\":[1,2]}]}")
                   .parse(d));
    }
    // R2) echec d'enregistrement : la revision reste a enregistrer, nouvel essai espace, puis reussite
    {
        const std::wstring dir = g_dir + L"\\r2_absent";
        RemoveDirectoryW(dir.c_str());
        store::Store s(dir + L"\\contacts.json");  // dossier absent : l'ecriture echoue
        App a;
        Saver sv(a.revision());
        CHECK(sv.step(0, a, s) == Saver::Step::Idle);
        a.add({1, 2}, 7, "sc-x", 1);
        nameNew(a, 0);
        CHECK(sv.step(1000, a, s) == Saver::Step::Failed && sv.dirty(a));
        CHECK(sv.step(2999, a, s) == Saver::Step::Waiting);  // 2 s d'attente
        CHECK(sv.step(3000, a, s) == Saver::Step::Failed);   // puis 4 s
        CHECK(sv.step(6999, a, s) == Saver::Step::Waiting);
        CreateDirectoryW(dir.c_str(), nullptr);
        CHECK(sv.step(7000, a, s) == Saver::Step::Saved && !sv.dirty(a) && store::exists(dir + L"\\contacts.json"));
        CHECK(sv.step(7001, a, s) == Saver::Step::Idle);
    }
    // R3) 13 contacts dans le fichier, 12 repris : lecture seule, le fichier n'est jamais reecrit
    {
        const auto p = fresh(L"r3");
        store::Data big;
        for (int i = 0; i < 13; ++i) {
            store::Contact c;
            c.id = "sc-" + std::to_string(i);
            c.model = 1;
            c.look = i % 12;
            big.contacts.push_back(c);
        }
        std::string json = store::toJson(big);
        CHECK(writeRaw(p, json));
        store::Store s(p);
        App a;
        const OpenReport r = openStore(s, a);
        CHECK(r.result == store::LoadResult::Ok && r.inFile == 13 && r.loaded == 12 && r.locked);
        Saver sv(a.revision());
        a.toggle();
        a.press(Key::Enter, 0);
        a.press(Key::Down, 0);
        a.press(Key::Enter, 0);
        a.press(Key::Enter, 0);
        CHECK(a.count() == 12 && a.readOnly && sv.step(0, a, s) == Saver::Step::Idle);
        CHECK(a.add({1, 3}, 7, "extra", 3) == -3);
        a.press(Key::Up, 0);
        a.press(Key::Enter, 0);
        a.press(Key::Enter, 0);
        CHECK(!a.at(0).sent && !sv.dirty(a));
        std::string after;
        CHECK(store::readFile(p, after) && after == json);
    }
    // R4) fichier d'une version plus recente : lecture seule, ni le principal ni le .bak ne sont touches
    {
        const auto p = fresh(L"r4");
        const std::string newer = "{\"format\": 2, \"contacts\": [{\"id\": \"sc-new\", \"nouveau\": {\"x\": 1}}], "
                                  "\"autre\": [1, {\"y\": 2}]}";
        App old = appWithTwo();
        CHECK(store::Store(p).save(toData(old)));
        const std::string oldJson = [&] {
            std::string t;
            store::readFile(p, t);
            return t;
        }();
        CHECK(writeRaw(p + L".bak", oldJson) && writeRaw(p, newer));
        store::Store s(p);
        App a;
        const OpenReport r = openStore(s, a);
        CHECK(r.result == store::LoadResult::Newer && r.locked && a.count() == 0);
        CHECK(!s.save(toData(appWithTwo())));
        std::string m, k;
        CHECK(store::readFile(p, m) && m == newer && store::readFile(p + L".bak", k) && k == oldJson);
        CHECK(!store::exists(p + L".corrupt"));
        // version plus recente illisible pour nous mais avec un format lisible en tete : toujours Newer, jamais Bad
        CHECK(writeRaw(p, "{\"format\": 3, \"contacts\": [ ??? ]}"));
        store::Store s2(p);
        store::Data d;
        CHECK(s2.load(d) == store::LoadResult::Newer && s2.locked());
    }
    // R5) mise a l'ecart du principal corrompu impossible : restauration en lecture seule, .bak sain intact
    {
        const auto p = fresh(L"r5");
        App a = appWithTwo();
        CHECK(store::Store(p).save(toData(a)));
        a.add({1, 4}, 7, "sc-c", 1);
        CHECK(store::Store(p).save(toData(a)));  // .bak = 2 contacts
        CHECK(writeRaw(p, "{ casse"));
        CreateDirectoryW((p + L".corrupt").c_str(), nullptr);  // un dossier bloque la copie .corrupt
        store::Store s(p);
        App b;
        const OpenReport r = openStore(s, b);
        CHECK(r.result == store::LoadResult::RestoredFromBackup && r.loaded == 2 && r.locked);
        CHECK(!s.save(toData(b)));
        std::string bak, mainF;
        CHECK(store::readFile(p + L".bak", bak) && bak.find("sc-b") != std::string::npos);
        CHECK(store::readFile(p, mainF) && mainF == "{ casse");
        RemoveDirectoryW((p + L".corrupt").c_str());
    }
    {
        const auto p = fresh(L"r6");
        const std::string newer = R"({"extra":{"format":1,"n":1.25},"format":2,"contacts":[]})";
        const std::string valid = R"({"extra":{"format":9},"format":1,"contacts":[]})";
        store::Data d;
        CHECK(store::Parser(valid).check(d) == store::Parsed::Ok);
        CHECK(store::Parser(newer).check(d) == store::Parsed::Newer);
        CHECK(writeRaw(p, valid) && writeRaw(p + L".bak", newer));
        store::Store s(p);
        CHECK(s.load(d) == store::LoadResult::Newer && s.locked() && !s.save(d));
        std::string t;
        CHECK(store::readFile(p + L".bak", t) && t == newer);
        CHECK(writeRaw(p, "broken") && writeRaw(p + L".bak", valid) && writeRaw(p + L".corrupt", "older"));
        store::Store s2(p);
        CHECK(s2.load(d) == store::LoadResult::RestoredFromBackup && !s2.locked());
        CHECK(store::readFile(p + L".corrupt", t) && t == "older");
        CHECK(!store::exists(p) && s2.save(d));
        CHECK(store::readFile(p + L".bak", t) && t == valid);
    }
    {
        const auto p = fresh(L"r7");
        const auto good = store::toJson(toData(appWithTwo()));
        CHECK(writeRaw(p + L".bak", good));
        store::Data d;
        CHECK(store::Parser(R"({"format":99999999999999999999,"contacts":[]})").check(d) == store::Parsed::Newer);
        for (const auto& value : {"\"1\"", "2.5", "2e0", "null", "true", "02"}) {
            const std::string bad = std::string("{\"format\":") + value + ",\"contacts\":[]}";
            CHECK(store::Parser(bad).check(d) == store::Parsed::Bad);
            CHECK(writeRaw(p, bad));
            store::Store st(p);
            CHECK(st.load(d) == store::LoadResult::RestoredFromBackup && !st.locked());
            CHECK(d.contacts.size() == 2 && !store::exists(p) && st.save(d));
            std::string t;
            CHECK(store::readFile(p + L".bak", t) && t == good);
        }
        std::string original;
        CHECK(store::readFile(p + L".corrupt", original) && original.find("\"1\"") != std::string::npos);
        store::Store missing(fresh(L"r8") + L"\\absent\\contacts.json");
        CHECK(missing.load(d) == store::LoadResult::Empty && !missing.locked());
        CHECK(!missing.save(d));
        App ro = appWithTwo();
        ro.readOnly = true;
        ro.toggle();
        ro.press(Key::Enter, 0);
        ro.press(Key::Down, 0);
        ro.press(Key::Enter, 0);
        CHECK(ro.screen == Screen::Detail && ro.button == 0 && !ro.confirmDelete);
        ro.edit(0).sent = true;
        ro.press(Key::Enter, 0);
        CHECK(ro.screen == Screen::Thread);
    }
    // id malveillant dans le JSON : contact non repris, fichier en lecture seule et jamais reecrit
    {
        const auto p = fresh(L"r9");
        const std::string evil =
            R"({"format":1,"contacts":[{"id":"sc-ok","model":"0x0000000000000001"},{"id":"..\\..\\evil","model":"0x0000000000000002"}]})";
        CHECK(writeRaw(p, evil));
        store::Store s(p);
        App a;
        const OpenReport r = openStore(s, a);
        CHECK(r.inFile == 2 && r.loaded == 1 && r.locked && a.readOnly && a.at(0).id == "sc-ok");
        CHECK(!s.save(toData(a)));
        std::string after;
        CHECK(store::readFile(p, after) && after == evil);
    }
    std::cout << "store OK\n";
    return 0;
}
