#pragma once
#include <array>
#include <cstddef>
#include <utility>

namespace gargantuan::terrain {
    // Shared exact emission order: fixed interior followed by four monotone
    // zipper strips. Emit returning false stops a pure query early.
    template<class CoreVertex,class OuterVertex,class OuterParameter,class EmitTriangle,class CheckWork>
    bool VisitHeightSurfaceTopology(double Step,const std::array<std::size_t,4>&Counts,
        CoreVertex Core,OuterVertex Outer,OuterParameter Parameter,EmitTriangle Emit,CheckWork Check){
        for(int Z=1;Z<31;++Z)for(int X=1;X<31;++X){
            const auto A=Core(X,Z),B=Core(X,Z+1),C=Core(X+1,Z+1),D=Core(X+1,Z);
            if(!Emit(X,Z,A,B,C,-1)||!Emit(X,Z,A,C,D,-1))return false;
        }
        for(unsigned Side=0;Side<4;++Side){
            const auto Inner=[&](unsigned Along){return Core(Side<2?((Side&1)?31u:1u):Along,
                Side<2?Along:((Side&1)?31u:1u));};
            const auto Strip=[&](auto A,auto B,auto C){if(Side==1||Side==2)std::swap(B,C);return Emit(0,0,A,B,C,int(Side));};
            std::size_t Oa{};unsigned Ia=1;
            while(Oa+1<Counts[Side]||Ia<31){
                Check();
                if(Oa+1<Counts[Side]&&(Ia==31||Parameter(Side,Oa+1)<=(Ia+1)*Step)){
                    if(!Strip(Outer(Side,Oa),Outer(Side,Oa+1),Inner(Ia)))return false;++Oa;
                }else{
                    if(!Strip(Outer(Side,Oa),Inner(Ia+1),Inner(Ia)))return false;++Ia;
                }
            }
        }
        return true;
    }
}
