// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#pragma once
#include <stdint.h>

typedef struct GridSample {
	uint32_t Vendor, Device, Type, Driver, Api, Family, ValidBits, Passes;
	float Nanoseconds;
	uint64_t Ticks;
	uint64_t CopyTicks, CopyBytes;
	uint32_t Copies;
	uint8_t Luid[8];
	uint32_t NodeMask;
	char Name[256];
} GridSample;

typedef struct GridResidency {
	uint64_t ReservedBytes, UsedBytes;
	uint32_t Buffers, Textures, Allocations;
	uint32_t PendingBuffers, PendingTextures, Submitted;
} GridResidency;

#ifdef __cplusplus
extern "C" {
	__declspec(dllimport) void GridBegin(void);
	__declspec(dllimport) int GridRead(GridSample *Out);
	__declspec(dllimport) int GridResources(GridResidency *Out);
}
#endif
