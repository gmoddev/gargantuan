// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
// Included by the opt-in copy of the pinned SDL Vulkan backend. The test
// records and submits on one thread and fences every frame before GridRead.
#include "GridStamps.h"

typedef struct GridProbe {
	VulkanRenderer *Owner;
	VulkanCommandBuffer *Command;
	VulkanCommandBuffer *Copy;
	GridSample Sample;
	VkQueryPool Pool;
	PFN_vkCreateQueryPool Create;
	PFN_vkDestroyQueryPool Destroy;
	PFN_vkGetQueryPoolResults Read;
	PFN_vkCmdResetQueryPool Reset;
	PFN_vkCmdWriteTimestamp Stamp;
	bool Armed, Ended, CopyEnded, Failed;
} GridProbe;

static __declspec(thread) GridProbe Probe;

static bool GridSetup(VulkanRenderer *Renderer)
{
	VkPhysicalDeviceProperties *Properties = &Renderer->physicalDeviceProperties.properties;
	VkQueryPoolCreateInfo Info = { VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO };
	VkQueueFamilyProperties *Families;
	Uint32 Count = 0;
	GridSample *Sample = &Probe.Sample;
	VkPhysicalDeviceIDProperties Id = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ID_PROPERTIES };
	VkPhysicalDeviceProperties2 All = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2 };
	if (!Renderer->vkGetPhysicalDeviceProperties2KHR || Properties->apiVersion < VK_API_VERSION_1_1) {
		return false;
	}
	All.pNext = &Id;
	Renderer->vkGetPhysicalDeviceProperties2KHR(Renderer->physicalDevice, &All);
	if (!Id.deviceLUIDValid) return false;
	SDL_memcpy(Sample->Luid, Id.deviceLUID, VK_LUID_SIZE);
	Sample->NodeMask = Id.deviceNodeMask;
	Renderer->vkGetPhysicalDeviceQueueFamilyProperties(Renderer->physicalDevice, &Count, NULL);
	if (Count <= Renderer->queueFamilyIndex) {
		return false;
	}
	Families = (VkQueueFamilyProperties *)SDL_calloc(Count, sizeof(*Families));
	if (!Families) {
		return false;
	}
	Renderer->vkGetPhysicalDeviceQueueFamilyProperties(Renderer->physicalDevice, &Count, Families);
	Sample->Family = Renderer->queueFamilyIndex;
	Sample->ValidBits = Count > Sample->Family ? Families[Sample->Family].timestampValidBits : 0;
	SDL_free(Families);
	Sample->Vendor = Properties->vendorID;
	Sample->Device = Properties->deviceID;
	Sample->Type = Properties->deviceType;
	Sample->Driver = Properties->driverVersion;
	Sample->Api = Properties->apiVersion;
	Sample->Nanoseconds = Properties->limits.timestampPeriod;
	SDL_strlcpy(Sample->Name, Properties->deviceName, sizeof(Sample->Name));
	if (!Sample->ValidBits || Sample->ValidBits > 64 || !(Sample->Nanoseconds > 0)) {
		return false;
	}
#define GRID_PROC(Field, Function) \
	Probe.Field = (PFN_##Function)Renderer->vkGetDeviceProcAddr(Renderer->logicalDevice, #Function); \
	if (!Probe.Field) return false
	GRID_PROC(Create, vkCreateQueryPool);
	GRID_PROC(Destroy, vkDestroyQueryPool);
	GRID_PROC(Read, vkGetQueryPoolResults);
	GRID_PROC(Reset, vkCmdResetQueryPool);
	GRID_PROC(Stamp, vkCmdWriteTimestamp);
#undef GRID_PROC
	Info.queryType = VK_QUERY_TYPE_TIMESTAMP;
	Info.queryCount = 4;
	if (Probe.Create(Renderer->logicalDevice, &Info, NULL, &Probe.Pool) != VK_SUCCESS) {
		return false;
	}
	Probe.Owner = Renderer;
	return true;
}

__declspec(dllexport) void GridBegin(void)
{
	Probe.Failed = Probe.Armed;
	Probe.Armed = true;
	Probe.Ended = false;
	Probe.Command = NULL;
	Probe.Copy = NULL;
	Probe.CopyEnded = false;
	Probe.Sample.CopyTicks = Probe.Sample.CopyBytes = Probe.Sample.Copies = 0;
	Probe.Sample.Passes = 0;
}

// Vertex/index uploads precede drawing, in the cache's own copy submission.
// Do not include lighting buffers, uniform traffic or readback commands.
static void GridCopy(VulkanRenderer *Renderer, VulkanCommandBuffer *Command, VulkanBuffer *Buffer, VkDeviceSize Size)
{
	if (!Probe.Armed || Probe.Failed || !(Buffer->usage & (SDL_GPU_BUFFERUSAGE_VERTEX | SDL_GPU_BUFFERUSAGE_INDEX))) return;
	// A HUD streams its own vertices inside the active render command after
	// scene passes. That time belongs to the render interval, never the
	// independent mesh transfer. Keep rejecting a second transfer command.
	if (Probe.Command == Command && Probe.Owner == Renderer && !Probe.Ended) return;
	if ((!Probe.Owner && !GridSetup(Renderer)) || Renderer != Probe.Owner ||
		Probe.CopyEnded || (Probe.Copy && Probe.Copy != Command)) {
		Probe.Failed = true;
		return;
	}
	if (++Probe.Sample.Copies == 1) {
		Probe.Copy = Command;
		Probe.Reset(Command->commandBuffer, Probe.Pool, 2, 2);
		Probe.Stamp(Command->commandBuffer, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, Probe.Pool, 2);
	}
	Probe.Sample.CopyBytes += Size;
}

static void GridPass(VulkanRenderer *Renderer, VulkanCommandBuffer *Command)
{
	if (!Probe.Armed || Probe.Failed) {
		return;
	}
	if ((!Probe.Owner && !GridSetup(Renderer)) || Renderer != Probe.Owner ||
		Probe.Ended || (Probe.Command && Probe.Command != Command)) {
		Probe.Failed = true;
		return;
	}
	if (++Probe.Sample.Passes == 1) {
		Probe.Command = Command;
		Probe.Reset(Command->commandBuffer, Probe.Pool, 0, 2);
		Probe.Stamp(Command->commandBuffer, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, Probe.Pool, 0);
	}
}

static void GridEnd(VulkanRenderer *Renderer, VulkanCommandBuffer *Command)
{
	if (Probe.Armed && Probe.Copy == Command && Probe.Owner == Renderer && !Probe.CopyEnded) {
		Probe.Stamp(Command->commandBuffer, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, Probe.Pool, 3);
		Probe.CopyEnded = true;
	}
	if (Probe.Armed && Probe.Command == Command && Probe.Owner == Renderer && !Probe.Ended) {
		Probe.Stamp(Command->commandBuffer, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, Probe.Pool, 1);
		Probe.Ended = true;
	}
}

__declspec(dllexport) int GridRead(GridSample *Out)
{
	Uint64 Results[4];
	*Out = Probe.Sample;
	if (!Probe.Armed) return -1;
	if (!Probe.Owner) return Probe.Failed ? -2 : -3;
	if (Probe.Failed) return -4;
	if (!Probe.Ended || (Probe.Copy && !Probe.CopyEnded)) return -5;
	Probe.Armed = false;
	if (Probe.Read(Probe.Owner->logicalDevice, Probe.Pool, 0, Probe.Copy ? 4 : 2, sizeof(Results),
			Results, sizeof(Uint64), VK_QUERY_RESULT_64_BIT) != VK_SUCCESS) {
		return -6;
	}
	Probe.Sample.Ticks = (Results[1] - Results[0]) & (~(Uint64)0 >> (64 - Probe.Sample.ValidBits));
	if (Probe.Copy) Probe.Sample.CopyTicks = (Results[3] - Results[2]) & (~(Uint64)0 >> (64 - Probe.Sample.ValidBits));
	*Out = Probe.Sample;
	return Out->Ticks ? 1 : -7;
}

// Quiescent test-only census on the rendering thread after the completion fence.
__declspec(dllexport) int GridResources(GridResidency *Out)
{
	VulkanRenderer *Renderer = Probe.Owner;
	if (!Renderer || Probe.Armed || !Renderer->memoryAllocator) return 0;
	SDL_zerop(Out);
	SDL_LockMutex(Renderer->submitLock);
	Out->Submitted = Renderer->submittedCommandBufferCount;
	SDL_UnlockMutex(Renderer->submitLock);
	SDL_LockMutex(Renderer->disposeLock);
	Out->PendingBuffers = Renderer->buffersToDestroyCount;
	Out->PendingTextures = Renderer->texturesToDestroyCount;
	SDL_UnlockMutex(Renderer->disposeLock);
	SDL_LockMutex(Renderer->allocatorLock);
	for (Uint32 I = 0; I < VK_MAX_MEMORY_TYPES; ++I) {
		const VulkanMemorySubAllocator *Sub = &Renderer->memoryAllocator->subAllocators[I];
		Out->Allocations += Sub->allocationCount;
		for (Uint32 J = 0; J < Sub->allocationCount; ++J) {
			const VulkanMemoryAllocation *A = Sub->allocations[J];
			Out->ReservedBytes += A->size;
			Out->UsedBytes += A->usedSpace;
			for (Uint32 K = 0; K < A->usedRegionCount; ++K) {
				if (A->usedRegions[K]->isBuffer) ++Out->Buffers;
				else ++Out->Textures;
			}
		}
	}
	SDL_UnlockMutex(Renderer->allocatorLock);
	return 1;
}

static void GridRelease(VulkanRenderer *Renderer)
{
	if (Probe.Owner == Renderer) {
		Probe.Destroy(Renderer->logicalDevice, Probe.Pool, NULL);
		SDL_zero(Probe);
	}
}
