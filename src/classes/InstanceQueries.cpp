#include "gargantuan/classes/Instance.hpp"
#include "gargantuan/reflection/InstanceClassRegistry.hpp"

#include <cstddef>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace gargantuan {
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

	bool Instance::IsA(std::string className) {
		auto *requested = InstanceClassRegistry::GetDefinitionByName(className);
		auto *actual = InstanceClassRegistry::GetDefinition(this);
		return requested && actual && actual->InheritedClassIds.contains(requested->Id);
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
		std::vector<std::shared_ptr<Instance>> descendants;
		CollectDescendants(descendants);
		return descendants;
	}

	std::shared_ptr<Instance> Instance::FindFirstChild(std::string name, std::optional<bool> recursive) {
		for (const auto &child : Children) {
			if (child->Name == name) return child;
			if (recursive.value_or(false)) {
				if (auto found = child->FindFirstChild(name, recursive)) return found;
			}
		};
		return nullptr;
	}

	std::shared_ptr<Instance> Instance::FindFirstChildOfClass(std::string className, std::optional<bool> recursive) {
		auto *requested = InstanceClassRegistry::GetDefinitionByName(className);
		if (!requested) return nullptr;
		for (const auto &child : Children) {
			if (InstanceClassRegistry::GetDefinition(child.get())->Id == requested->Id) return child;
			if (recursive.value_or(false)) {
				if (auto found = child->FindFirstChildOfClass(className, recursive)) return found;
			}
		};
		return nullptr;
	}

	std::shared_ptr<Instance> Instance::FindFirstChildWhichIsA(std::string className, std::optional<bool> recursive) {
		for (const auto &child : Children) {
			if (child->IsA(className)) return child;
			if (recursive.value_or(false)) {
				if (auto found = child->FindFirstChildWhichIsA(className, recursive)) return found;
			}
		};
		return nullptr;
	}

	std::shared_ptr<Instance> Instance::FindFirstDescendant(std::string name) {
		return FindFirstChild(name, true);
	}

	std::shared_ptr<Instance> Instance::FindFirstDescendantOfClass(std::string className) {
		return FindFirstChildOfClass(className, true);
	}

	std::shared_ptr<Instance> Instance::FindFirstDescendantWhichIsA(std::string className) {
		return FindFirstChildWhichIsA(className, true);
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

	std::shared_ptr<Instance> Instance::FindFirstAncestor(std::string name) {
		auto current = ParentReference.lock();
		while (current) {
			if (current->Name == name) return current;
			current = current->ParentReference.lock();
		}
		return nullptr;
	}

	std::shared_ptr<Instance> Instance::FindFirstAncestorOfClass(std::string className) {
		auto *requested = InstanceClassRegistry::GetDefinitionByName(className);
		if (!requested) return nullptr;
		auto current = ParentReference.lock();
		while (current) {
			if (InstanceClassRegistry::GetDefinition(current.get())->Id == requested->Id) {
				return current;
			}
			current = current->ParentReference.lock();
		}
		return nullptr;
	}

	std::shared_ptr<Instance> Instance::FindFirstAncestorWhichIsA(std::string className) {
		auto current = ParentReference.lock();
		while (current) {
			if (current->IsA(className)) {
				return current;
			}
			current = current->ParentReference.lock();
		}
		return nullptr;
	}
}
