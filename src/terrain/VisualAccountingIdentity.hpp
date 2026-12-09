// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <limits>
#include <set>
#include <tuple>
#include <type_traits>

namespace gargantuan::terrain {
    struct SurfaceMesh;
    struct SurfaceMaterialField;
    struct VisualAccountingOverflow{unsigned Reason{};std::size_t Slots{},Entries{},KeyBytes{};};
    // Owned workspace, not a cross-query identity cache. A fresh generation
    // invalidates every logical table without clearing the entire key arena.
    // A slot's words are read only under its current generation stamp.
    struct VisualAccountingScratch {
        static constexpr std::size_t Capacity=2u*1024u*1024u;
        alignas(std::max_align_t) std::array<std::byte,Capacity> Storage;
        std::array<std::uint32_t,Capacity/sizeof(std::uintptr_t)> Stamps{};
        std::uint32_t Generation{1};
        std::size_t Used{};
        void Reset()noexcept{
            Used=0;
            if(Generation==std::numeric_limits<std::uint32_t>::max()){Stamps.fill(0);Generation=1;}
            else ++Generation;
        }
        bool Current(const void*Slot)const noexcept{
            return Stamps[(static_cast<const std::byte*>(Slot)-Storage.data())/sizeof(std::uintptr_t)]==Generation;
        }
        void Mark(const void*Slot)noexcept{
            Stamps[(static_cast<const std::byte*>(Slot)-Storage.data())/sizeof(std::uintptr_t)]=Generation;
        }
        template<class T>T*Table(std::size_t Count){
            static_assert(std::is_trivially_copyable_v<T>&&std::is_trivially_destructible_v<T>);
            static_assert(alignof(T)>=alignof(std::uintptr_t));
            static_assert(alignof(T)<=alignof(std::max_align_t));
            if(Used>Capacity)throw VisualAccountingOverflow{1,Count,Used,sizeof(T)};
            const auto Start=(Used+alignof(T)-1)&~(alignof(T)-1);
            if(Start>Capacity||Count>(Capacity-Start)/sizeof(T))throw VisualAccountingOverflow{1,Count,Used,sizeof(T)};
            auto*Result=reinterpret_cast<T*>(Storage.data()+Start);
            Used=Start+Count*sizeof(T);return Result;
        }
    };
    template<class Key>class OrderedVisualAccountingSet:public std::set<Key>{
    public:explicit OrderedVisualAccountingSet(VisualAccountingScratch* =nullptr){}
    };
    template<class Key>class FlatVisualAccountingSet {
        // Dense Current+Published cover masters/fields and detached draws can
        // exceed tile count. Other identity families use the smaller table.
        static constexpr std::size_t Slots=(!std::is_pointer_v<Key>||std::is_same_v<Key,const SurfaceMesh*>||
            std::is_same_v<Key,const SurfaceMaterialField*>)?16384:8192,MaximumProbes=512;
        static constexpr std::size_t Words=[] {if constexpr(std::is_pointer_v<Key>)return std::size_t(1);else return std::tuple_size_v<Key>;}();
        using StoredKey=std::array<std::uintptr_t,Words>;
        VisualAccountingScratch*Scratch;StoredKey*Values{};std::size_t Count{};bool Empty{};
        static StoredKey Encode(const Key&Value)noexcept{
            if constexpr(std::is_pointer_v<Key>)return {reinterpret_cast<std::uintptr_t>(Value)};
            else return std::apply([](auto...P){static_assert((std::is_pointer_v<decltype(P)>&&...));
                return StoredKey{reinterpret_cast<std::uintptr_t>(P)...};},Value);
        }
        static std::uint64_t Mix(std::uint64_t Value)noexcept{
            Value^=Value>>30;Value*=0xbf58476d1ce4e5b9ULL;Value^=Value>>27;
            Value*=0x94d049bb133111ebULL;return Value^(Value>>31);
        }
        static std::size_t Hash(const Key&Value)noexcept{
            if constexpr(std::is_pointer_v<Key>)return std::size_t(Mix(reinterpret_cast<std::uintptr_t>(Value)));
            else{std::uint64_t Result{};std::apply([&](auto...P){((Result=Mix(Result^reinterpret_cast<std::uintptr_t>(P))),...);},Value);return std::size_t(Result);}
        }
    public:
        explicit FlatVisualAccountingSet(VisualAccountingScratch*Value):Scratch(Value){}
        struct InsertResult{bool second;};
        [[nodiscard]]std::size_t size()const noexcept{return Count;}
        InsertResult insert(const Key&Value){
            if(Value==Key{}){if(Empty)return {false};Empty=true;++Count;return {true};}
            if(!Values){if(!Scratch)throw VisualAccountingOverflow{};Values=Scratch->Table<StoredKey>(Slots);}
            const auto Encoded=Encode(Value);
            auto At=Hash(Value)&(Slots-1);
            for(std::size_t Probe=0;Probe<MaximumProbes;++Probe,At=(At+1)&(Slots-1)){
                if(Scratch->Current(Values+At)){if(Values[At]==Encoded)return {false};}
                else{
                    if(Count>=Slots*3/4)throw VisualAccountingOverflow{2,Slots,Count,sizeof(Key)};
                    std::construct_at(Values+At,Encoded);Scratch->Mark(Values+At);++Count;return {true};
                }
            }
            throw VisualAccountingOverflow{3,Slots,Count,sizeof(Key)}; // exact original fallback, never a truncated charge
        }
        template<class...Args>InsertResult emplace(Args...Values){return insert(Key{Values...});}
    };
    // Fresh synchronous accounting only. A known exact current-key match
    // avoids discovering the entire current inventory. On the first miss,
    // enumerate that ORIGINAL inventory before charging any detached identity.
    // One set handles both current and already charged aliases; no extra table,
    // cross-call fact, resource pin or publication authority is introduced.
    template<class Key,template<class>class IdentitySet>class CurrentVisualAccountingSet {
        IdentitySet<Key>Seen;bool CompleteCurrent{};
    public:
        explicit CurrentVisualAccountingSet(VisualAccountingScratch*Scratch=nullptr):Seen(Scratch){}
        template<class Matches,class Inventory>bool RetainDetached(const Key&Value,Matches&&KnownCurrent,Inventory&&VisitCurrent){
            if(!Seen.insert(Value).second)return false;
            if(CompleteCurrent)return true;
            if(KnownCurrent())return false;
            bool Found=false;
            VisitCurrent([&](const Key&Current){Found|=Current==Value;Seen.insert(Current);});
            CompleteCurrent=true;return !Found;
        }
    };
}
