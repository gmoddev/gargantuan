#include "InstanceSignals.hpp"
#include "gargantuan/InstanceProperty.hpp"
#include "gargantuan/datatypes/Signal.hpp"
#include "gargantuan/reflection/InstanceClassRegistry.hpp"

#include <atomic>
#include <cstdint>
#include <functional>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <variant>

namespace gargantuan {
	std::function<void()> Instance::ObservePropertyCommitted(std::string Name, std::function<void()> Callback) {
		// Identity is shared across otherwise isolated runtime owners; registry
		// contents remain local to each Instance and are accessed on its Main.
		static std::atomic<std::uint64_t> LastToken{0};
		auto Previous = LastToken.load(std::memory_order_relaxed);
		do {
			if (Previous == std::numeric_limits<std::uint64_t>::max())
				throw std::overflow_error("[Reactive:Property] Subscription identity exhausted");
		} while (!LastToken.compare_exchange_weak(Previous, Previous + 1, std::memory_order_relaxed));
		const auto Token = Previous + 1;
		std::function<void()> Disconnect = [Weak = weak_from_this(), Name, Token] {
			if (auto Target = Weak.lock(); Target && Target->PropertyObservers) {
				auto &All = Target->PropertyObservers->Subscribers;
				if (auto Found = All.find(Name); Found != All.end()) {
					Found->second.erase(Token); if (Found->second.empty()) All.erase(Found);
				}
				if (All.empty()) Target->PropertyObservers.reset();
			}
		};
		if (!PropertyObservers) PropertyObservers = std::make_unique<PropertyObservationState>();
		try { PropertyObservers->Subscribers[Name].emplace(Token, std::move(Callback)); }
		catch (...) {
			auto &All = PropertyObservers->Subscribers;
			if (auto Found = All.find(Name); Found != All.end() && Found->second.empty()) All.erase(Found);
			if (All.empty()) PropertyObservers.reset();
			throw;
		}
		return Disconnect;
	}

	void Instance::NotifyNativePropertyCommitted(std::string_view Name) {
		if (!PropertyObservers) return;
		const auto Found = PropertyObservers->Subscribers.find(std::string(Name));
		if (Found == PropertyObservers->Subscribers.end()) return;
		// Only ReactiveRuntime can register. These callbacks invalidate graph
		// records without evaluation, mutation or subscriber-list reentry.
		for (const auto &[Token, Callback] : Found->second) Callback();
	}

	SignalConnection::Pointer Instance::OnceRetiring(DestroyingSignal::TypedCallback Callback) {
		AssertIsAlive();
		auto Connection = Destroying->Once(std::move(Callback));
		Connection->RetirementCleanup = true;
		return Connection;
	}

	std::shared_ptr<Signal<std::monostate>> Instance::GetPropertyChangedSignal(std::string propertyName) {
		if (PropertyChangedSignals.contains(propertyName)) return PropertyChangedSignals[propertyName];

		auto signal = std::make_shared<Signal<std::monostate>>();
		auto property = FindProperty(propertyName);

		if (!property) throw std::runtime_error("Property does not exist");
		PropertyChangedSignals.emplace(propertyName, signal);
		return signal;
	};

	void InstanceSignals::DisconnectAll(Instance &Object) {
		if (auto Definition = InstanceClassRegistry::GetDefinition(&Object)) {
			for (const auto &[Name, Property] : Definition->AllProperties) {
				(void)Name;
				if (Property && Property->Signal && Property->ReadSignal) {
					if (auto Signal = Property->ReadSignal(&Object)) Signal->DisconnectAll();
				}
			}
		}
		for (auto &[Name, Signal] : Object.PropertyChangedSignals) {
			(void)Name;
			if (Signal) Signal->DisconnectAll();
		}
		Object.PropertyChangedSignals.clear();
	}
}
