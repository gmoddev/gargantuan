// SPDX-License-Identifier: MPL-2.0
#pragma once
#include "gargantuan/reactive/Graph.hpp"
#include "gargantuan/runtime/ObjectId.hpp"
#include <string_view>
#include <cstddef>
#include <memory>
#include <lua.h>
namespace gargantuan {
class ScriptEngine;
class ReactiveRuntime : public std::enable_shared_from_this<ReactiveRuntime> {
  public:
    explicit ReactiveRuntime(ScriptEngine &Engine);
    ~ReactiveRuntime();
    void Flush();
    void Shutdown() noexcept;
    void RetireScope(reactive::ScopeId Scope, bool UserCleanup = false) noexcept;
    void DrainRetiredScopes() noexcept;
    reactive::Graph::Statistics GetStatistics() const;
    std::size_t GetLuaReferenceCount() const;
    bool IsStopped() const;
    bool HasPropertyBinding(ObjectId Target, std::string_view Group) const;
    static int Scope(lua_State *L);
    static int Peek(lua_State *L);
    static int Use(lua_State *L);
    static int Batch(lua_State *L);
    static int ScopeValue(lua_State *L);
    static int ScopeComputed(lua_State *L);
    static int ScopeFromProperty(lua_State *L);
    static int ScopeBind(lua_State *L);
    static int ScopeNew(lua_State *L);
    static int ScopeApply(lua_State *L);
    static int OnEvent(lua_State *L);
    static int ScopeObserver(lua_State *L);
    static int ScopeChild(lua_State *L);
    static int ScopeCollection(lua_State *L, const char *Name);
    static int ScopeAnimation(lua_State *L, bool Spring);
    static int AnimationControl(lua_State *L, const char *Operation);
    static int ScopeCleanup(lua_State *L);
    static int ScopeDestroy(lua_State *L);
    static int ValueSet(lua_State *L);
    static int ObserverChange(lua_State *L);
    static int ObserverBind(lua_State *L);
    static int Disconnect(lua_State *L);
  private:
    struct Impl;
    std::unique_ptr<Impl> State;
};
int OpenLibReactive(lua_State *L);
}
