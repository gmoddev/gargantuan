#include "terrain/RegionalNumericReadWait.hpp"
#include <iostream>
#include <stdexcept>
using namespace gargantuan;using namespace gargantuan::terrain;
namespace{void Require(bool V,const char*M){if(!V)throw std::runtime_error(M);}}
int main()try{
    const RegionalNumericContext C{1,2,3,4};const RegionalNumericReadWait W{C,{-2,0,-3,1},7};
    for(auto State:{RegionalNumericState::Requested,RegionalNumericState::Generating,RegionalNumericState::Loading}){
        Require(RegionalNumericReadWait::Transient(State,false),"transient numeric row refused");
        for(unsigned N=0;N<64;++N)Require(W.Observe(C,true,true,7,State,false)==RegionalNumericWake::None,"unchanged blocker spun/rearmed");
        Require(!RegionalNumericReadWait::Transient(State,true),"refinement exclusion became numeric sleep");
    }
    Require(!RegionalNumericReadWait::Transient(RegionalNumericState::Ready,false)&&!RegionalNumericReadWait::Transient(RegionalNumericState::Failed,false),"ready/cut or failed row became sleep");
    Require(W.Observe(C,true,true,7,RegionalNumericState::Ready,false)==RegionalNumericWake::Ready,"numerical Ready failed to release original cut service");
    Require(W.Observe(C,true,true,8,RegionalNumericState::Requested,false)==RegionalNumericWake::Replacement,"same-key generation ABA stayed latched");
    Require(W.Observe(C,true,false,0,RegionalNumericState::Requested,false)==RegionalNumericWake::Removed,"removed input stayed latched");
    Require(W.Observe(C,false,true,7,RegionalNumericState::Requested,false)==RegionalNumericWake::Support,"negative membership/physical support failed to wake");
    auto D=C;++D.Revision;Require(W.Observe(D,true,true,7,RegionalNumericState::Loading,false)==RegionalNumericWake::Context,"synchronous context change failed to wake");
    D=C;++D.Epoch;Require(W.Observe(D,true,true,7,RegionalNumericState::Loading,false)==RegionalNumericWake::Context,"old owner lifetime revived");
    D=C;++D.TargetGeneration;Require(W.Observe(D,true,true,7,RegionalNumericState::Loading,false)==RegionalNumericWake::Context,"replacement target revived old wait");
    D=C;++D.Policy;Require(W.Observe(D,true,true,7,RegionalNumericState::Loading,false)==RegionalNumericWake::Context,"policy/mode retirement revived old wait");
    auto Revision=UINT64_MAX;bool Exhausted{};AdvanceRegionalNumericContext(Revision,Exhausted);
    Require(Revision==UINT64_MAX&&Exhausted,"context overflow reused an old revision");
    Require(W.Observe(C,true,true,7,RegionalNumericState::Failed,false)==RegionalNumericWake::Failed,"provider failure hidden as infinite wait");
    std::cout<<"[Terrain:RegionalNumericWait] Stable transient, Ready-before-cut, ABA/remove/context/support/failure controls PASS\n";return 0;
}catch(const std::exception&E){std::cerr<<"[Terrain:RegionalNumericWait] "<<E.what()<<'\n';return 1;}
