// Runs the game's code from memory, without converted code: see walk.c
#pragma once
#include "cpu.h"
struct Op;
struct Op *walk_read(const u8 *src, u32 lo, u32 hi, int half); void walk_go(Cpu *C, const struct Op *all, int half); int walk(Cpu *C);
