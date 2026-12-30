// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#pragma once
#include "GridStamps.h"

#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <dxgi1_4.h>
#include <wrl/client.h>
#include <iostream>

namespace gridbench {
	// The external guard monitors temperatures, games and competing GPU work.
	// Ordinarily also stop on any input. Only an explicitly attended run
	// may continue through unrelated mouse or keyboard activity.
	struct Stop {};
	struct Guard {
		bool Desktop;
		bool RequireIdle;
		DWORD Input{};
		Guard(bool Desktop, bool Attended) : Desktop(Desktop), RequireIdle(Desktop && !Attended) {
			SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
			if (RequireIdle) {
				Input = Last();
				const auto Age = GetTickCount() - Input;
				if (Age < 60000 || Age >= 0x80000000u) throw Stop{};
			}
			Poll();
		}

		static DWORD Last() {
			LASTINPUTINFO Event{sizeof(Event), 0};
			if (!GetLastInputInfo(&Event)) throw Stop{};
			return Event.dwTime;
		}
		void Poll() const {
			if ((RequireIdle && Last() != Input) || GetFileAttributesW(L"StopGrid.flag") != INVALID_FILE_ATTRIBUTES)
				throw Stop{};
		}
	};

	inline bool Matches(std::string_view Name, bool Desktop) {
		return Name.find(Desktop ? "RX 7900 XT" : "GTX 1650 SUPER") != Name.npos && Name.find("XTX") == Name.npos;
	}

	struct Adapter {
		Microsoft::WRL::ComPtr<IDXGIAdapter3> Device;
		DXGI_QUERY_VIDEO_MEMORY_INFO Local{}, Shared{};
		std::uint64_t Physical{};

		void Identify(const GridSample &Sample, bool Desktop) {
			// VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU. The sample is produced
			// inside the actual SDL Vulkan graphics command buffer.
			Check(Sample.Type == 2 && Sample.Vendor == (Desktop ? 0x1002u : 0x10deu) && Matches(Sample.Name, Desktop),
				"unexpected Vulkan physical device");
			Microsoft::WRL::ComPtr<IDXGIFactory4> Factory;
			Check(SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&Factory))), "DXGI factory unavailable");
			LUID Id;
			static_assert(sizeof(Id) == sizeof(Sample.Luid));
			std::memcpy(&Id, Sample.Luid, sizeof(Id));
			Check(Sample.NodeMask == 1, "expected a single GPU node");
			const auto Status = Factory->EnumAdapterByLuid(Id, IID_PPV_ARGS(&Device));
			if (FAILED(Status)) {
				std::cerr << "[Grid:DXGI] adapter result=" << std::hex << Status << std::dec << '\n';
				throw std::runtime_error("no DXGI adapter matching Vulkan LUID");
			}
			DXGI_ADAPTER_DESC1 Description;
			Check(SUCCEEDED(Device->GetDesc1(&Description)) && !(Description.Flags & DXGI_ADAPTER_FLAG_SOFTWARE)
				&& Description.VendorId == Sample.Vendor && Description.DeviceId == Sample.Device
				&& Description.AdapterLuid.LowPart == Id.LowPart && Description.AdapterLuid.HighPart == Id.HighPart,
				"Vulkan and DXGI identities disagree");
			Physical = Description.DedicatedVideoMemory;
			Check(Device && Physical, "no corresponding dedicated hardware adapter");
			std::cout << "[Grid:Vulkan] name=" << Sample.Name << " vendor=" << Sample.Vendor << " device=" << Sample.Device
				<< " type=" << Sample.Type << " driver=" << Sample.Driver << " api=" << Sample.Api
				<< " family=" << Sample.Family << " bits=" << Sample.ValidBits << " periodNs=" << Sample.Nanoseconds
				<< " dedicated=" << Physical << " matchedLuid=1" << std::endl;
		}

		void Update() {
			Check(SUCCEEDED(Device->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &Local))
				&& SUCCEEDED(Device->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_NON_LOCAL, &Shared))
				&& Local.Budget && Local.CurrentUsage, "DXGI usage unavailable");
			if (Local.CurrentUsage > .7 * std::min(Physical, Local.Budget)) throw Stop{};
		}
	};
}
