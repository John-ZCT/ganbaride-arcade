#pragma once
extern int arcade, arcade_over; int arcade_hook(Cpu *C); int arcade_keep(void);                         // arcade: 0 = the normal game, 1 = the arcade version, 2 = straight to the EX boss, 3 = only the card book, until arcade_over
