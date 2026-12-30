// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#pragma once
#include <stdint.h>

typedef struct GridSample {
	uint32_t Vendor, Device, Type, Driver, Api, Family, ValidBits, Passes;
	float Nanoseconds;
	uint64_t Ticks;
	uint8_t Luid[8];
	uint32_t NodeMask;
	char Name[256];
} GridSample;

#ifdef __cplusplus
extern "C" {
	__declspec(dllimport) void GridBegin(void);
	__declspec(dllimport) int GridRead(GridSample *Out);
}
#endif
