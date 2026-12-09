#include "gargantuan/population/NavigationGrid.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <limits>
#include <queue>

namespace gargantuan::population {
namespace {
using Clock=std::chrono::steady_clock;
bool Finite(glm::vec3 P) { return std::isfinite(P.x)&&std::isfinite(P.y)&&std::isfinite(P.z); }
std::uint64_t Elapsed(Clock::time_point Start) {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now()-Start).count();
}
}
const char *NavigationStatusName(NavigationStatus Value) noexcept {
#define AI_NAV_NAME(Name) case NavigationStatus::Name: return #Name
    switch(Value) {
    AI_NAV_NAME(Ok); AI_NAV_NAME(Preparing); AI_NAV_NAME(Pending); AI_NAV_NAME(Running);
    AI_NAV_NAME(Ready); AI_NAV_NAME(Following); AI_NAV_NAME(Arrived); AI_NAV_NAME(Partial);
    AI_NAV_NAME(PartialEnd); AI_NAV_NAME(Unreachable); AI_NAV_NAME(StartBlocked); AI_NAV_NAME(GoalBlocked);
    AI_NAV_NAME(OutOfBounds); AI_NAV_NAME(StartChanged); AI_NAV_NAME(Unavailable);
    AI_NAV_NAME(UnsupportedGeometry); AI_NAV_NAME(GeometryChanged); AI_NAV_NAME(ProfileMismatch);
    AI_NAV_NAME(StaleHandle); AI_NAV_NAME(StaleTicket); AI_NAV_NAME(StaleIntent);
    AI_NAV_NAME(StaleEmbodiment); AI_NAV_NAME(Cancelled); AI_NAV_NAME(Obstructed);
    AI_NAV_NAME(OwnershipChanged);
    AI_NAV_NAME(Capacity); AI_NAV_NAME(InvalidArgument); AI_NAV_NAME(WorkerFailed); AI_NAV_NAME(Stopped);
    }
#undef AI_NAV_NAME
    return "InvalidArgument";
}
bool ValidNavigationConfiguration(const NavigationConfiguration &C) noexcept {
    return Finite(C.Origin)&&glm::all(glm::lessThanEqual(glm::abs(C.Origin),glm::vec3(90000)))&&
        C.Width>=2&&C.Width<=128&&C.Depth>=2&&C.Depth<=128&&std::isfinite(C.CellSize)&&C.CellSize>=.25f&&C.CellSize<=8&&
        std::isfinite(C.Radius)&&C.Radius>=.05f&&C.Radius<=8&&std::isfinite(C.Height)&&C.Height>=2*C.Radius&&C.Height<=32&&
        std::isfinite(C.Margin)&&C.Margin>=.01f&&C.Margin<=.25f;
}
NavigationBuildResult BuildNavigationGrid(const NavigationConfiguration &C, std::uint64_t Generation,
    const std::vector<NavigationBox> &Boxes, const std::atomic_bool &Cancelled) {
    const auto Started=Clock::now(); NavigationBuildResult Result;
    const auto Finish=[&](NavigationStatus Status) { Result.Status=Status;Result.Nanoseconds=Elapsed(Started);return Result; };
    if(!ValidNavigationConfiguration(C)||Boxes.size()>1024) return Finish(NavigationStatus::InvalidArgument);
    auto Grid=std::make_shared<NavigationGrid>();Grid->Configuration=C;Grid->Generation=Generation;
    Grid->Walkable.resize(C.Width*C.Depth);std::vector<std::uint8_t> Blocked(C.Width*C.Depth);
    const float Feet=C.Origin.y-C.Height*.5f, Padding=C.CellSize*.5f+C.Radius+C.Margin;
    for(const auto &B:Boxes) {
        if(Cancelled.load(std::memory_order_relaxed)) return Finish(NavigationStatus::Cancelled);
        if(!Finite(B.Minimum)||!Finite(B.Maximum)||glm::any(glm::greaterThan(glm::abs(B.Minimum),glm::vec3(100000)))||
            glm::any(glm::greaterThan(glm::abs(B.Maximum),glm::vec3(100000)))||glm::any(glm::greaterThanEqual(B.Minimum,B.Maximum)))
            return Finish(NavigationStatus::UnsupportedGeometry);
        const bool Support=std::abs(B.Maximum.y-Feet)<=.005f;
        if(!Support && (B.Maximum.y<=Feet+.005f||B.Minimum.y>=Feet+C.Height+C.Margin)) continue;
        const float Inset=Support?Padding:-Padding;
        int X0=std::max(0,static_cast<int>(std::ceil((B.Minimum.x+Inset-C.Origin.x)/C.CellSize)));
        int Z0=std::max(0,static_cast<int>(std::ceil((B.Minimum.z+Inset-C.Origin.z)/C.CellSize)));
        int X1=std::min(static_cast<int>(C.Width)-1,static_cast<int>(std::floor((B.Maximum.x-Inset-C.Origin.x)/C.CellSize)));
        int Z1=std::min(static_cast<int>(C.Depth)-1,static_cast<int>(std::floor((B.Maximum.z-Inset-C.Origin.z)/C.CellSize)));
        for(int Z=Z0;Z<=Z1;++Z) for(int X=X0;X<=X1;++X) {
            if(++Grid->RasterTouches>2'000'000) return Finish(NavigationStatus::Capacity);
            if((Grid->RasterTouches&255)==0 && Cancelled.load(std::memory_order_relaxed)) return Finish(NavigationStatus::Cancelled);
            (Support?Grid->Walkable:Blocked)[Z*C.Width+X]=1;
        }
    }
    for(std::size_t I=0;I<Grid->Walkable.size();++I) Grid->Walkable[I]&=!Blocked[I];
    Result.Grid=std::move(Grid);return Finish(NavigationStatus::Ready);
}
NavigationPath FindNavigationPath(const NavigationGrid &Grid, glm::vec3 Start, glm::vec3 Goal,
    std::uint32_t MaximumExpansions, const std::atomic_bool &Cancelled) {
    const auto Started=Clock::now();NavigationPath Result;const auto &C=Grid.Configuration;
    const auto Finish=[&](NavigationStatus Status) {Result.Status=Status;Result.Nanoseconds=Elapsed(Started);return Result;};
    if(!ValidNavigationConfiguration(C)||!Finite(Start)||!Finite(Goal)||MaximumExpansions<1||MaximumExpansions>16384||
        Grid.Walkable.size()!=C.Width*C.Depth) return Finish(NavigationStatus::InvalidArgument);
    const auto Cell=[&](glm::vec3 P)->int {
        if(std::abs(P.y-C.Origin.y)>.1f) return -1;
        const auto X=std::floor((P.x-C.Origin.x)/C.CellSize+.5f), Z=std::floor((P.z-C.Origin.z)/C.CellSize+.5f);
        if(X<0||Z<0||X>=C.Width||Z>=C.Depth) return -1;
        return static_cast<int>(Z)*C.Width+static_cast<int>(X);
    };
    const int Source=Cell(Start), Target=Cell(Goal);
    if(Source<0||Target<0) return Finish(NavigationStatus::OutOfBounds);
    if(!Grid.Walkable[Source]) return Finish(NavigationStatus::StartBlocked);
    if(!Grid.Walkable[Target]) return Finish(NavigationStatus::GoalBlocked);
    const int Count=C.Width*C.Depth;
    std::vector<int> Cost(Count,std::numeric_limits<int>::max()), Parent(Count,-1);
    struct Candidate {int F,G,Index;bool operator<(const Candidate &Other) const {
        return F!=Other.F?F>Other.F:Index>Other.Index; }};
    std::vector<Candidate> Storage;Storage.reserve(4*MaximumExpansions+4);
    const auto HeapCapacity=Storage.capacity();
    std::priority_queue<Candidate,std::vector<Candidate>> Open(std::less<Candidate>{},std::move(Storage));
    const auto Distance=[&](int I) {return std::abs(I%static_cast<int>(C.Width)-Target%static_cast<int>(C.Width))+
        std::abs(I/static_cast<int>(C.Width)-Target/static_cast<int>(C.Width));};
    Cost[Source]=0;Open.push({Distance(Source),0,Source});int Best=Source;bool Reached=false;
    while(!Open.empty()&&Result.Expanded<MaximumExpansions) {
        if((Result.Expanded&63)==0&&Cancelled.load(std::memory_order_relaxed)) return Finish(NavigationStatus::Cancelled);
        const auto Current=Open.top();Open.pop();if(Current.G!=Cost[Current.Index]) continue;
        ++Result.Expanded;if(Distance(Current.Index)<Distance(Best)) Best=Current.Index;
        if(Current.Index==Target) {Best=Target;Reached=true;break;}
        const int X=Current.Index%C.Width, Z=Current.Index/C.Width;
        const int Neighbors[4]={X>0?Current.Index-1:-1,X+1<static_cast<int>(C.Width)?Current.Index+1:-1,
            Z>0?Current.Index-static_cast<int>(C.Width):-1,Z+1<static_cast<int>(C.Depth)?Current.Index+static_cast<int>(C.Width):-1};
        for(int Next:Neighbors) if(Next>=0&&Grid.Walkable[Next]&&Current.G+1<Cost[Next]) {
            Cost[Next]=Current.G+1;Parent[Next]=Current.Index;Open.push({Cost[Next]+Distance(Next),Cost[Next],Next});
        }
    }
    Result.ScratchBytes=Cost.capacity()*sizeof(int)+Parent.capacity()*sizeof(int)+HeapCapacity*sizeof(Candidate);
    if(!Reached&&Open.empty()) return Finish(NavigationStatus::Unreachable);
    std::vector<int> Reverse;for(int I=Best;I>=0;I=Parent[I]) Reverse.push_back(I);
    std::reverse(Reverse.begin(),Reverse.end());
    Result.ScratchBytes+=Reverse.capacity()*sizeof(int);
    for(std::size_t I=0;I<Reverse.size();++I) {
        if(I>0&&I+1<Reverse.size()&&Reverse[I]-Reverse[I-1]==Reverse[I+1]-Reverse[I]) continue;
        if(Result.Points.size()==255) {Reached=false;break;}
        const int Node=Reverse[I];Result.Points.push_back(C.Origin+glm::vec3((Node%C.Width)*C.CellSize,0,(Node/C.Width)*C.CellSize));
    }
    if(Reached) Result.Points.push_back(Goal);
    return Finish(Reached?NavigationStatus::Ready:NavigationStatus::Partial);
}
}
