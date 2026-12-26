// The separate arcade version: every card and arcade version unlocked, no GP, straight into the arcade. The game's own code runs as it is;
// arcade_hook is asked at each call of a function of the game and changes what a few of them are given or answer.
#include "hw.h"
#include "arcade.h"
#include "net.h"
u32 fight;                                                                      // the battle that runs now
int arcade, arcade_over;                                                                     // 0 = the normal game
#define APP rd32(C, 0x20a67a4)                                                  // the game's main object
#define SAVED (APP + 0x700)                                                     // its saved values: name, cards, GP, arcade versions
// The favourite cards stay in arcade.sav: 32 cards with their number in front, then 8 special cards the same way
static int ready; static u8 *favourites(void) { Cpu *C = &cpu9; return mainram + (SAVED + 0x2e6 & 0x3fffff); }
int arcade_keep(void) {                                                         // did they change?
    if (!ready || (!memcmp(kept, "FAV1", 4) && !memcmp(kept + 4, favourites(), 84))) return 0;
    memcpy(kept, "FAV1", 4); memcpy(kept + 4, favourites(), 84); return 1;
}
static void remember(void) {
    if (ready) return; ready = 1; u16 f[42]; memcpy(f, kept + 4, 84); int ok = !memcmp(kept, "FAV1", 4) && f[0] <= 32 && f[33] <= 8;
    for (int i = 0; ok && i < 42; i++) if (i != 33 && i && i <= (i < 33 ? f[0] : 33 + f[33]) && f[i] >= 705) ok = 0;      // a damaged file
    if (ok) memcpy(favourites(), f, 84);
}
static void unlock(Cpu *C) {
    const u32 s = SAVED; static const u8 name[14] = {0xe9, 0x30, 0xa4, 0x30, 0xc8, 0x30}, sjis[14] = {0x83, 0x89, 0x83, 0x43, 0x83, 0x67};
    if (!rd16(C, s)) for (int i = 0; i < 14; i++) wr8(C, s + i, name[i]), wr8(C, s + 14 + i, sjis[i]);
    for (int i = 0; i < 705; i++) wr8(C, s + 0x22 + i, 9);
    for (int i = 0; i < 32; i++) wr16(C, s + 0x33a + i * 2, 0xffff);           // no "new cards"
    remember(); wr32(C, s + 0x37c, 999999); wr16(C, s + 0x380, 9); wr16(C, s + 0x2e4, 32);     // GP, arcade versions, places for favourite hero cards
}
// The card book: its list of categories has a page more, for the skills of the cards. The page uses the four rows and the movements of the second page, which is never next to it.
#include "skills.h"
enum { PAGE = 0x6bf2, BEFORE = 0x6bf4, TIME = 0x6c28 };           // places in the book: page of the list of categories, the page before, steps left to choose in a battle against a friend
static u32 book, left; static int fifth, skill, only;                                 // fifth: the four rows are on the new page. skill: the category that is open, 1-4 as in skills.h, or 0. only: what is counted or listed now
static u32 longer(u32 t) { return net_on && t == 900 && left < 900 ? 1800 : t; }      // twice the time to choose a card, from each start of the countdown. left: its last value
static int book_hook(Cpu *C) {
    u32 *r = C->r; const u32 back = r[14];
    switch (C->pc) {
    case 0x204c6b4:                                                             // goes to step r[1]
        if (back == 0x204cb18) { book = r[0]; fifth = skill = only = 0; if (zh_page) wr16(C, book + 0x6bec, 5), wr16(C, book + 0x6bf0, 20); }      // the first one. The names of the new rows come from zh-hant.dat or ja.dat
        if (back == 0x205c06c) {                                                // the category that was chosen. The new ones are the list of all cards, with fewer cards
            const int now = r[1] > 17 ? r[1] - 17 : 0; if (now) r[1] = 5;
            if (now != skill) wr16(C, r[0] + 0x278, 0), wr16(C, r[0] + 0x27e, 0); skill = now;       // from its beginning
        }
        return 0;
    case 0x2059fb4: left = rd8(C, r[0] + 0x6c2c) ? longer(rd32(C, r[0] + TIME)) : 0; if (left) wr32(C, r[0] + TIME, left); return 0;      // the countdown, each step while the book is open
    case 0x2034f48:                                                             // plays movement r[2]
        if (back < 0x205b7d4 || back > 0x205c040) { if (back == 0x20628b4 && r[2] == 0x142) r[2] = 0x13f; return 0; }
        if (back == 0x205ba38 || back == 0x205bcbc || back == 0x205bf14) { if (rd16(C, r[0] + PAGE) == 4 || (back == 0x205bf14 && rd16(C, r[0] + BEFORE) == 4)) r[2] = 0x55; }      // waits until the rows stand still
        else if (r[2] >= 0x50 && r[2] <= 0x56) r[2] -= 0x30;
        return 0;
    case 0x205793c: if (r[1] == 4) r[1] = 1; return 0;                          // another row
    case 0x20582e8:                                                             // makes the rows of a page
        if (r[1] == 0x50) r[1] = 0x20, fifth = 1; else if (r[1] == 0x20) fifth = 0;
        return 0;
    case 0x2058e2c: case 0x204fb58: case 0x20521c8:                             // counts the cards of a row
        if (!fifth || (back != 0x2058644 && back != 0x2058688 && back != 0x2058658 && back != 0x2058694)) return 0;
        only = (r[9] & 3) + 1; r[0] = r[10]; r[1] = 1; C->pc = 0x2059070; return 1;
    case 0x2059070: if (back == 0x205cc3c) only = skill; else if (back != 0x2058644 && back != 0x2058688 && back != 0x2058658 && back != 0x2058694) only = 0; return 0;      // goes through all cards
    case 0x2058d80:                                                             // may card r[1] be listed?
        if (!only || back != 0x20590c8 || skills[r[1]] == '0' + only) return 0;
        r[0] = 0; C->pc = back; return 1;
    case 0x202b214:                                                             // draws picture r[3]
        if (back == 0x2054ee0 && fifth && r[3] >= 8 && r[3] <= 11) r[3] += 116;     // the names of the new rows, see MORE in zh-hant/pictures.py
        if (back == 0x205495c && skill && r[3] == 104) r[3] = 127 + skill;        // and above the list
        if (back == 0x204dbfc && longer(rd32(C, r[13] + 0x64)) >= 16 * 60) {    // the countdown only has pictures up to 20 and stands at 15 before that. The one for 20 gets the two digits
            const u32 n = longer(rd32(C, r[13] + 0x64)) / 60, part = rd32(C, rd32(C, rd32(C, rd32(C, r[0] + 8) + 16) + 131 * 4) + 4);
            r[3] = 131; wr16(C, part + 12, n / 10 * 16); wr16(C, part + 32, n % 10 * 16);
        }
        return 0;
    }
    return 0;
}
static int to_shop;                                                             // the next fight scene only leads to the choice of the arcade version
int arcade_hook(Cpu *C) {
    u32 *r = C->r;
    if (net_on && net_hook(C)) return 1;
    if (book_hook(C)) return 1;
    switch (C->pc) {
    case 0x20354fc:                                                             // new scene, r0 = which one. In place of the title and the main menu: a fight scene, as after a fight
        LOG("scene %04x (frame %u)\n", r[0], frame);
        if (r[0] == 1 || r[0] == 0xa001) unlock(C);                             // again after each fight, which gives a "new" card
        if (r[0] == 1 && arcade == 3) { arcade_over = book != 0; r[0] = 0x611c; r[2] = r[3] = 0; return 0; }      // only the card book, and when it is left, the end
        if (r[0] == 1) {
            wr16(C, APP + 0x4a4, 0x20); wr16(C, APP + 0x4a6, net_on ? 2 : 1); r[0] = 0x4000; r[2] = r[3] = 0; to_shop = !net_on;
            if (net_on) { wr16(C, APP + 0x4aa, 1); wr16(C, APP + 0x4ac, net_version); net_version = (net_version + 1) % 9; wr16(C, APP + 0x4b0, net_on - 1); for (int i = 0; i < 15; i++) wr8(C, APP + 0x10 + i, 0); net_begin(C); }   // a battle against the friend
        }
        return 0;
    case 0x2052700:                                                             // the fight scene, r0, would start the fight. Its step 2 loads what the arcade needs and goes there
        if (!to_shop) return 0;
        to_shop = 0; wr16(C, r[0] + 0x50, 2); r[0] = 0; C->pc = r[14]; return 1;
    case 0x2065c88:                                                             // choice of the arcade version, step 16: pays 100 GP, 2 at a time
        if (rd16(C, r[0] + 0x52) == 16) wr32(C, r[0] + 0x228, 0x31), wr32(C, r[0] + 0x224, 999999);
        return 0;
    case 0x2066ee0:                                                             // in front of the machine, step 3: play or only buy a card. Goes on as if the card had come: to the choice of the strength
        if (rd16(C, r[0] + 0x50) == 1 && (rd16(C, r[0] + 0x52) | 1) == 3) wr32(C, r[0] + 0x1b0, 1), wr16(C, r[0] + 0x52, 7);
        return 0;
    case 0x20683f0: C->pc = r[14]; return 1;                                    // the GP on the screen
    case 0x21289bc:                                                             // the fight's script asks for a mark of the player: after every hard fight that was won comes the EX stage, not only after some
        if (r[2] == 0x80000) LOG("EX stage? %08x %08x\n", rd32(C, r[0] + 0x4c0), rd32(C, r[0] + 0x314));
        if (r[2] == 0x80000 && (rd32(C, r[0] + 0x4c0) & 0x40100c00) == 0x400) wr32(C, r[0] + 0x314, rd32(C, r[0] + 0x314) | 0x80000);
        return 0;
    case 0x213f268: {                                                           // the script's "go on elsewhere if": in the EX version, the way to the first round after the belt leads to the EX stage
        const u32 p = rd32(C, r[0] + 0x14), to = rd32(C, p + 12), ex = p + 0x11688 - (to == 0x10 ? 0x17f8 : to == 0xfffffe64 ? 0x19a4 : 0x1a44);
        if (arcade != 2 || rd32(C, p + 4) != 0x26000001 || rd32(C, p + 8) != 0x40000000 || rd32(C, ex) != 0xfefe0008 || rd32(C, ex + 0x34) != 0xfefe4109) return 0;
        wr32(C, r[0] + 0x14, ex); C->pc = r[14]; return 1; }
    case 0x2120ea8: LOG("fight %08x (frame %u)\n", r[0], frame); fight = r[0]; return 0;
    }
    return 0;
}
