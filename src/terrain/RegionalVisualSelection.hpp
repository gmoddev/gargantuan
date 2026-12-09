#pragma once
#include "gargantuan/runtime/VisualTile.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>

namespace gargantuan::terrain {
    // Geometry-only adjacency discovery. No readiness, borrowed map/query,
    // payload, renderer permit or publication decision survives in this owner.
    struct RegionalSelectionIdentity {
        std::uint64_t Epoch{},Policy{},Membership{};
        double Spacing{},MinimumY{};
        bool operator==(const RegionalSelectionIdentity&)const=default;
        bool IsValid()const{return Epoch&&Policy&&Membership&&std::isfinite(Spacing)&&Spacing>0&&std::isfinite(MinimumY);}
    };
    class RegionalVisualSelection {
    public:
        static constexpr std::size_t MaximumKeys=2048,MaximumPeers=12;
        struct Row {std::array<std::uint16_t,MaximumPeers>Peers{};std::uint8_t Count{};bool Complete{true};};
        enum class Phase {Empty,Acquire,Contacts,Order,Ready,Unsupported};
    private:
        RegionalSelectionIdentity Identity;
        std::array<VisualTileKey,MaximumKeys>Keys;
        std::array<Row,MaximumKeys>Rows;
        Phase State{Phase::Empty};
        std::size_t Count{},KeyIndex{},OrderRow{},OrderAt{1},ShiftAt{},Operations{},Probes{};
        unsigned Levels{},Level{},Offset{};
        std::optional<VisualTileKey>Last;
        static std::int64_t Floor(std::int64_t Value,std::int64_t Divisor){return Value/Divisor-(Value%Divisor<0);}
        std::optional<VisualTileKey>Make(std::int64_t X,std::int64_t Z,unsigned L)const{
            const auto Span=(std::int64_t(1)<<L)*32;
            const auto Y=std::floor(Identity.MinimumY/(Span*Identity.Spacing));
            if(!std::isfinite(Y)||Y<double(INT64_MIN)||Y>=double(INT64_MAX))return {};
            VisualTileKey K{X,std::int64_t(Y),Z,std::uint8_t(L),VisualTileKind::ExteriorHeight};
            return K.IsValid()?std::optional(K):std::nullopt;
        }
        static bool Touches(VisualTileKey A,VisualTileKey B){
            const auto S=A.Span(),T=B.Span();
            return A.X*S<=(B.X+1)*T&&B.X*T<=(A.X+1)*S&&A.Z*S<=(B.Z+1)*T&&B.Z*T<=(A.Z+1)*S;
        }
        void Add(std::size_t A,std::size_t B){
            auto&R=Rows[A];if(R.Count==MaximumPeers){R.Complete=false;return;}
            R.Peers[R.Count++]=std::uint16_t(B);
        }
        void ContactUnit(){
            if(KeyIndex==Count){State=Phase::Order;return;}
            const auto K=Keys[KeyIndex];
            if(Level<K.Level)Level=K.Level;
            if(Level>VisualTileKey::MaximumLevel){++KeyIndex;Level=Offset=0;return;}
            if(!(Levels&(1u<<Level))){++Level;Offset=0;return;}
            const auto Divisor=std::int64_t(1)<<(Level-K.Level);
            const auto Other=Make(Floor(K.X,Divisor)+int(Offset/3)-1,Floor(K.Z,Divisor)+int(Offset%3)-1,Level);
            if(++Offset==9){Offset=0;++Level;}
            if(!Other||*Other==K||(Other->Level==K.Level&&*Other<K))return;
            ++Probes;
            const auto End=Keys.begin()+Count,At=std::lower_bound(Keys.begin(),End,*Other);
            if(At==End||*At!=*Other||!Touches(K,*Other))return;
            const auto N=std::size_t(At-Keys.begin());Add(KeyIndex,N);Add(N,KeyIndex);
        }
        void OrderUnit(){
            if(OrderRow==Count){State=Phase::Ready;return;}
            auto&R=Rows[OrderRow];
            if(OrderAt>=R.Count){++OrderRow;OrderAt=1;ShiftAt=0;return;}
            if(!ShiftAt)ShiftAt=OrderAt;
            if(ShiftAt&&R.Peers[ShiftAt]<R.Peers[ShiftAt-1]){
                std::swap(R.Peers[ShiftAt],R.Peers[ShiftAt-1]);
                if(--ShiftAt)return;
            }
            ++OrderAt;ShiftAt=0;
        }
    public:
        void Reset(RegionalSelectionIdentity Value){
            Identity=Value;State=Value.IsValid()?Phase::Acquire:Phase::Unsupported;
            Count=KeyIndex=OrderRow=ShiftAt=Operations=Probes=0;OrderAt=1;Levels=Level=Offset=0;Last.reset();
        }
        bool Current(RegionalSelectionIdentity Value)const{return State==Phase::Ready&&Identity==Value;}
        bool Matches(RegionalSelectionIdentity Value)const{return State!=Phase::Empty&&Identity==Value;}
        Phase GetPhase()const{return State;}
        std::size_t Size()const{return Count;}
        std::size_t GetOperations()const{return Operations;}
        std::size_t GetProbes()const{return Probes;}
        VisualTileKey GetKey(std::size_t N)const{return Keys[N];}
        const Row&GetRow(std::size_t N)const{return Rows[N];}
        // One unit: acquire one copied key via bounded ordered-map lookup;
        // one <=2048-key binary probe and at most two fixed row appends; or
        // one pair compare/swap. Allocation is separately admitted/measured by
        // the Main owner. No complete sort, closure or currentness call is a unit.
        template<class KeySet>
        std::size_t Advance(const KeySet&Values,RegionalSelectionIdentity Value,std::size_t Quota){
            if(!Matches(Value))Reset(Value);
            std::size_t Used{};
            while(Used<Quota&&State!=Phase::Ready&&State!=Phase::Unsupported){
                if(State==Phase::Acquire){
                    const auto At=Last?Values.upper_bound(*Last):Values.begin();
                    if(At==Values.end()){State=Phase::Contacts;}
                    else if(Count==MaximumKeys){State=Phase::Unsupported;}
                    else{
                        const auto K=*At;const auto Expected=K.IsValid()?Make(K.X,K.Z,K.Level):std::nullopt;
                        if(!Expected||K!=*Expected)State=Phase::Unsupported;
                        else{Keys[Count]=K;Rows[Count++]={};Last=K;Levels|=1u<<K.Level;}
                    }
                }else if(State==Phase::Contacts)ContactUnit();
                else if(State==Phase::Order)OrderUnit();
                ++Used;++Operations;
            }
            return Used;
        }
    };
    static_assert(RegionalVisualSelection::MaximumKeys<UINT16_MAX);
    static_assert(sizeof(RegionalVisualSelection)<=128*1024);
}
