// Battle against a friend over the network
#pragma once
#include "cpu.h"
extern int net_on;                                       // 0 = no friend, 1 = connected, this side opened the room (player 1), 2 = connected, player 2
extern volatile int net_lost;                            // the friend is gone
extern int net_delay, net_version;                       // both given by the side that opened the room: steps (of two frames) between pressing a button and its effect; arcade version - 1 of the first battle
int lobby(int side, char pin[8], void (*tell)(const char *), const volatile int *cancel);   // waits until a friend is connected (1), or cancelled (0). side 1 opens a room and writes its PIN, side 2 joins the one with this PIN. tell: what happens, see net.c
int net_direct(int side, int port, const char *peer);    // tests: talk to "address:port" from this port, no lobby
int net_hook(Cpu *C);                                    // arcade.c: the game's wireless functions
void net_begin(Cpu *C), net_poll(void), net_bye(void);
