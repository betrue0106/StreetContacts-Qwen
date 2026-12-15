#pragma once
// la manette pilote l'application pendant qu'elle est ouverte.
// - lecture : XInput (manette Xbox), sinon les actions du jeu (PAD::IS_CONTROL_PRESSED) ;
// - blocage : PAD::DISABLE_CONTROL_ACTION(0, action, false) a chaque tick, comme le menu de VISE
//   (listes de scripts/lib/ui_kit_game.luau, build 1.0.2.1).
#include <windows.h>
#include <Xinput.h>
#include <vise_game.hpp>
#include <cstdint>
namespace sc {
namespace padid {
constexpr std::uint64_t Disable = 0xF863094301664992ull;  // PAD::DISABLE_CONTROL_ACTION (i32, u32, b)
constexpr std::uint64_t Pressed = 0x6A8DA5B50C5DE432ull;  // PAD::IS_CONTROL_PRESSED (i32, u32) -> b
}  // namespace padid
// Actions lues par le menu de VISE : familles GAME_MENU_*, SCRIPT_PAD_*, FRONTEND_*.
inline constexpr std::uint32_t kReadUp[3] = {0x911CB09E, 0x0DC15ADD, 0x6319DB71};
inline constexpr std::uint32_t kReadDown[3] = {0x4403F97F, 0xB1DA5574, 0x05CA7C52};
inline constexpr std::uint32_t kReadAccept[3] = {0x43DBF61F, 0x37933367, 0xC7B5340A};
inline constexpr std::uint32_t kReadBack[3] = {0x308588E6, 0x22A3B800, 0x156F7119};
inline constexpr std::uint32_t kReadLeft[3] = {0xAD7FCC5B, 0x1AF81D9E, 0xA65EBAB4};
inline constexpr std::uint32_t kReadRight[3] = {0x65F9EC5B, 0x82A9B758, 0xDEB34313};
// Actions de jeu coupees par le menu de VISE (telephone, saut, tir, visee, deplacement...).
inline constexpr std::uint32_t kGameplay[] = {
    0x4CF871D0, 0x0F39B3D4, 0x972F8D1E, 0xE8342FF2, 0x580C4473, 0xF1301666, 0xAC4BD4F1, 0xD9D0E1C0,
    0x8FFC75D6, 0xCEFD9220, 0x07CE1E61, 0xF84FA74F, 0xB2F377E8, 0xE30CD707, 0xDE794E3E, 0xDB096B85,
    0x06052D11, 0x7DCA9C75, 0xB73BCA77, 0xF19BE385, 0x9469BE68, 0xCEE12B50, 0xD0842EDF, 0xF78D7337,
    0x7F8D09B8, 0x9959A6F0, 0xF8982F00, 0xF63A17F9, 0x26A18F47, 0x09A92B8B, 0xF6BB7378, 0x424BD2D2,
    0xFEFAB9B4, 0x63A0D258, 0x65D24C98, 0x22E0F7E7, 0x9785CE13, 0x889A626F, 0x4D8FB4C1, 0xFDA83190};

enum PadBit : unsigned { PUp = 1, PDown = 2, PAccept = 4, PBack = 8, PLeft = 16, PRight = 32 };

class Pad {
public:
    // XInput : charge dynamiquement (le chargeur de VISE est lui-meme xinput1_4.dll).
    bool xinput() {
        if (!tried_) {
            tried_ = true;
            HMODULE m = GetModuleHandleW(L"xinput1_4.dll");
            if (!m) m = LoadLibraryW(L"xinput1_4.dll");
            if (m) get_ = reinterpret_cast<Get>(reinterpret_cast<void*>(GetProcAddress(m, "XInputGetState")));
        }
        return get_ != nullptr;
    }
    // Etat courant des 4 boutons utiles, toutes manettes XInput confondues ; -1 si aucune manette.
    int readXInput() {
        if (!xinput()) return -1;
        unsigned bits = 0;
        bool any = false;
        for (DWORD i = 0; i < XUSER_MAX_COUNT; ++i) {
            XINPUT_STATE s{};
            if (get_(i, &s) != ERROR_SUCCESS) continue;
            any = true;
            const WORD b = s.Gamepad.wButtons;
            if (b & XINPUT_GAMEPAD_DPAD_UP) bits |= PUp;
            if (b & XINPUT_GAMEPAD_DPAD_DOWN) bits |= PDown;
            if (b & XINPUT_GAMEPAD_DPAD_LEFT) bits |= PLeft;
            if (b & XINPUT_GAMEPAD_DPAD_RIGHT) bits |= PRight;
            if (b & XINPUT_GAMEPAD_A) bits |= PAccept;
            if (b & XINPUT_GAMEPAD_B) bits |= PBack;
        }
        return any ? int(bits) : -1;
    }
    // Repli : les actions du jeu (toute manette que le jeu lit).
    static unsigned readGame(const vise::game::NativeInvoker& inv) {
        auto any = [&](const std::uint32_t (&l)[3]) {
            for (std::uint32_t h : l)
                if (inv.call<bool>(padid::Pressed, std::int32_t(0), h)) return true;
            return false;
        };
        return (any(kReadUp) ? PUp : 0u) | (any(kReadDown) ? PDown : 0u) | (any(kReadAccept) ? PAccept : 0u) |
               (any(kReadBack) ? PBack : 0u) | (any(kReadLeft) ? PLeft : 0u) | (any(kReadRight) ? PRight : 0u);
    }
    // Coupe les commandes du jeu pour ce tick. Avec XInput, coupe aussi les commandes de menu
    // (pour que le telephone du jeu ne reagisse pas en dessous) ; sinon on en a besoin pour lire.
    static void block(const vise::game::NativeInvoker& inv, bool menuToo) {
        for (std::uint32_t h : kGameplay) inv.invoke_void(padid::Disable, std::int32_t(0), h, false);
        if (!menuToo) return;
        for (const auto* l : {&kReadUp, &kReadDown, &kReadAccept, &kReadBack, &kReadLeft, &kReadRight})
            for (std::uint32_t h : *l) inv.invoke_void(padid::Disable, std::int32_t(0), h, false);
    }
    // Front montant : boutons appuyes depuis la lecture precedente.
    unsigned edges(unsigned now) {
        const unsigned e = now & ~prev_;
        prev_ = now;
        return e;
    }
    void sync(unsigned now) { prev_ = now; }  // a l'ouverture : un bouton deja tenu ne compte pas
private:
    using Get = DWORD(WINAPI*)(DWORD, XINPUT_STATE*);
    Get get_ = nullptr;
    bool tried_ = false;
    unsigned prev_ = 0;
};
}  // namespace sc
