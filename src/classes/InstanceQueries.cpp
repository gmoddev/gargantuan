#include "gargantuan/classes/Instance.hpp"
#include "gargantuan/reflection/InstanceClassRegistry.hpp"

#include <cstddef>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace gargantuan {
	namespace {
		// The frozen schema cannot change during a synchronous search. Hold the
		// lookup key and requested class once, while checking each actual class.
		bool Inherits(Instance *Value, const InstanceClassDefinition *Requested) {
			const auto *Actual = InstanceClassRegistry::GetDefinition(Value);
			return Requested && Actual && Actual->InheritedClassIds.contains(Requested->Id);
		}

		// Keep direct searches free of recursion and preserve preorder in
		// recursive searches, including when a later sibling also matches.
		template <bool Recursive>
		std::shared_ptr<Instance> SearchChildren(const Instance &Root, const auto &Matches) {
			for (const auto &Child : Root.Children) {
				if (Matches(*Child)) return Child;
				if constexpr (Recursive) {
					if (!Child->Children.empty()) {
						if (auto Found = SearchChildren<true>(*Child, Matches)) return Found;
					}
				}
			}
			return nullptr;
		}

		std::shared_ptr<Instance> FindChild(const Instance &Root, bool Recursive, const auto &Matches) {
			return Recursive ? SearchChildren<true>(Root, Matches) : SearchChildren<false>(Root, Matches);
		}

		std::shared_ptr<Instance> FindAncestor(std::shared_ptr<Instance> Parent, const auto &Matches) {
			for (; Parent; Parent = Parent->ParentReference.lock()) {
				if (Matches(*Parent)) return Parent;
			}
			return nullptr;
		}
	}

	std::optional<std::shared_ptr<Instance>> Instance::GetParent() const {
		if (auto parent = ParentReference.lock()) return parent;
		return std::nullopt;
	}

	std::function<void()> Instance::BindChildren(std::function<void(std::shared_ptr<Instance> inst)> callback) {
		for (auto &child : Children) {
			callback(child);
		}

		auto conn = ChildAdded->Connect(callback);
		return [conn]() { conn->Disconnect(); };
	}

	std::function<void()> Instance::BindDescendants(std::function<void(std::shared_ptr<Instance> inst)> callback) {
		for (auto &child : GetDescendants()) {
			callback(child);
		}

		auto conn = DescendantAdded->Connect(callback);
		return [conn]() { conn->Disconnect(); };
	}

	std::string Instance::GetFullName() {
		std::vector<std::string_view> path;

		size_t totalLength = 0;
		std::shared_ptr<Instance> owner;
		Instance *current = this;

		while (current) {
			auto &name = current->Name;
			path.push_back(name);
			totalLength += name.size() + 1;
			owner = current->ParentReference.lock();
			current = owner.get();
		};

		if (path.empty()) {
			return "";
		}

		if (totalLength > 0) {
			totalLength--;
		}

		std::string fullName;
		fullName.reserve(totalLength);

		auto begin = path.rbegin();
		for (auto it = begin; it != path.rend(); ++it) {
			if (it != begin) {
				fullName.push_back('.');
			}
			fullName.append(*it);
		}

		return fullName;
	};

	bool Instance::IsA(std::string ClassName) {
		return Inherits(this, InstanceClassRegistry::GetDefinitionByName(ClassName));
	}

	std::vector<std::shared_ptr<Instance>> Instance::GetChildren() {
		return Children;
	}

	void Instance::CollectDescendants(std::vector<std::shared_ptr<Instance>> &descendants) {
		for (const auto &child : Children) {
			descendants.push_back(child);
			child->CollectDescendants(descendants);
		}
	}

	std::vector<std::shared_ptr<Instance>> Instance::GetDescendants() {
		std::vector<std::shared_ptr<Instance>> Result;
		Result.reserve(Children.size());
		CollectDescendants(Result);
		return Result;
	}

	std::shared_ptr<Instance> Instance::FindFirstChild(std::string Name, std::optional<bool> Recursive) {
		return FindChild(*this, Recursive.value_or(false), [&](const Instance &Child) { return Child.Name == Name; });
	}

	std::shared_ptr<Instance> Instance::FindFirstChildOfClass(std::string ClassName, std::optional<bool> Recursive) {
		const auto *Requested = InstanceClassRegistry::GetDefinitionByName(ClassName);
		if (!Requested) return nullptr;
		return FindChild(*this, Recursive.value_or(false), [Requested](Instance &Child) {
			return InstanceClassRegistry::GetDefinition(&Child)->Id == Requested->Id;
		});
	}

	std::shared_ptr<Instance> Instance::FindFirstChildWhichIsA(std::string ClassName, std::optional<bool> Recursive) {
		if (Children.empty()) return nullptr;
		const auto *Requested = InstanceClassRegistry::GetDefinitionByName(ClassName);
		if (!Requested) return nullptr;
		return FindChild(*this, Recursive.value_or(false), [Requested](Instance &Child) {
			return Inherits(&Child, Requested);
		});
	}

	std::shared_ptr<Instance> Instance::FindFirstDescendant(std::string Name) {
		return FindFirstChild(std::move(Name), true);
	}

	std::shared_ptr<Instance> Instance::FindFirstDescendantOfClass(std::string ClassName) {
		return FindFirstChildOfClass(std::move(ClassName), true);
	}

	std::shared_ptr<Instance> Instance::FindFirstDescendantWhichIsA(std::string ClassName) {
		return FindFirstChildWhichIsA(std::move(ClassName), true);
	}

	bool Instance::IsDescendantOf(std::shared_ptr<Instance> Ancestor) {
		for (auto Parent = ParentReference.lock(); Parent; Parent = Parent->ParentReference.lock())
			if (Parent == Ancestor) return true;
		return false;
	}

	bool Instance::IsAncestorOf(std::shared_ptr<Instance> Descendant) {
		return Descendant && Descendant->IsDescendantOf(shared_from_this());
	}

	std::vector<std::shared_ptr<Instance>> Instance::GetAncestors() {
		std::vector<std::shared_ptr<Instance>> Result;
		for (auto Parent = ParentReference.lock(); Parent; Parent = Parent->ParentReference.lock())
			Result.push_back(Parent);
		return Result;
	}

	std::shared_ptr<Instance> Instance::FindFirstAncestor(std::string Name) {
		return FindAncestor(ParentReference.lock(), [&](const Instance &Parent) { return Parent.Name == Name; });
	}

	std::shared_ptr<Instance> Instance::FindFirstAncestorOfClass(std::string ClassName) {
		const auto *Requested = InstanceClassRegistry::GetDefinitionByName(ClassName);
		if (!Requested) return nullptr;
		return FindAncestor(ParentReference.lock(), [Requested](Instance &Parent) {
			return InstanceClassRegistry::GetDefinition(&Parent)->Id == Requested->Id;
		});
	}

	std::shared_ptr<Instance> Instance::FindFirstAncestorWhichIsA(std::string ClassName) {
		auto First = ParentReference.lock();
		if (!First) return nullptr;
		const auto *Requested = InstanceClassRegistry::GetDefinitionByName(ClassName);
		if (!Requested) return nullptr;
		return FindAncestor(std::move(First), [Requested](Instance &Parent) { return Inherits(&Parent, Requested); });
	}
}
