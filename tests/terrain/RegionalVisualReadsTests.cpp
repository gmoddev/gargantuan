#include "terrain/RegionalVisualReads.hpp"
#include "terrain/SourceExteriorInputs.hpp"
#include "terrain/ExteriorHeightReadEnvelope.hpp"
#include <iostream>
#include <stdexcept>
using namespace gargantuan;
using namespace gargantuan::terrain;
namespace {
    void Require(bool Value,const char*Message){if(!Value)throw std::runtime_error(Message);}
}
int main()try{
    const VisualTileKey Key{-2,0,-3,0,VisualTileKind::ExteriorHeight};
    auto Pin=std::make_shared<const int>(7);
    RegionalVisualReads A;A.Inputs=Pin;A.Metadata.push_back({Key,0});
    RegionalVisualReadFact F;F.Key=Key;F.Generation=3;F.Identity[0]=Pin.get();A.Facts.push_back(F);
    Require(CompareRegionalVisualReads(A,A)==RegionalVisualReadDifference::None,"stable owned read rejected");
    auto B=A;B.Metadata.clear();Require(CompareRegionalVisualReads(A,B)==RegionalVisualReadDifference::Membership,"deleted metadata accepted");
    B=A;B.Facts.push_back(F);Require(CompareRegionalVisualReads(A,B)==RegionalVisualReadDifference::Membership,"new potential member accepted");
    B=A;B.Facts[0].Generation=4;Require(CompareRegionalVisualReads(A,B)==RegionalVisualReadDifference::Positive,"ABA generation accepted");
    B=A;B.Facts[0].Identity[0]=nullptr;Require(CompareRegionalVisualReads(A,B)==RegionalVisualReadDifference::Positive,"missing positive payload accepted");
    B=A;++B.Epoch;Require(CompareRegionalVisualReads(A,B)==RegionalVisualReadDifference::Context,"replacement source lifetime accepted");
    B=A;++B.PolicyRevision;Require(CompareRegionalVisualReads(A,B)==RegionalVisualReadDifference::Context,"policy revision accepted");
    B=A;B.CanonicalBinding.Bytes[0]=1;Require(CompareRegionalVisualReads(A,B)==RegionalVisualReadDifference::Context,"source binding replacement accepted");
    auto Other=std::make_shared<const int>(7);B=A;B.Facts[0].Identity[0]=Other.get();
    Require(CompareRegionalVisualReads(A,B)==RegionalVisualReadDifference::Positive,"equal replacement payload accepted");
    B=A;B.RawWithoutFine=true;Require(CompareRegionalVisualReads(A,B)==RegionalVisualReadDifference::Anchor,"raw/fine absence ignored");
    B=A;B.PhysicalContact=true;Require(CompareRegionalVisualReads(A,B)==RegionalVisualReadDifference::Anchor,"physical contact ignored");
    B=A;B.Facts[0].Mesh={1,1,RenderMeshDomain::Terrain};
    Require(CompareRegionalVisualReads(A,B)==RegionalVisualReadDifference::Positive,"same-key physical identity ignored");
    B=A;B.Overrides.push_back({{-2,100,-3},{},true});
    Require(CompareRegionalVisualReads(A,B)==RegionalVisualReadDifference::Override,"all-Y explicit override ignored");
    Require(ExteriorHeightCoreContact({-1,-1,0},{0,0,0})&&!ExteriorHeightCoreContact({-1,-1,0},{1,1,0}),
        "negative-coordinate closed corner anchor predicate changed");
    Require(ExteriorReadsOverride({-1,-1,0},{-1,100,-1})&&!ExteriorReadsOverride({-1,-1,0},{10,100,10}),
        "all-Y halo override predicate became a3D or global fence");
    B=A;auto Anchor=F;Anchor.Kind=RegionalVisualReadKind::VolumeAnchor;Anchor.Key={0,0,0,0};B.Facts.push_back(Anchor);
    Require(CompareRegionalVisualReads(A,B)==RegionalVisualReadDifference::Membership,"new closed-corner L0 anchor accepted");
    B=A;B.Metadata.push_back({{40,0,40,0,VisualTileKind::ExteriorHeight},0});
    Require(CompareRegionalVisualReads(A,B)==RegionalVisualReadDifference::None,"irrelevant inserted metadata became numeric demand");
    const std::weak_ptr<const int>Weak=Pin;Pin.reset();Require(!Weak.expired(),"record did not own captured identity lifetime");
    B=A;B.Facts.resize(RegionalVisualReads::MaximumFacts+1);
    Require(CompareRegionalVisualReads(A,B)==RegionalVisualReadDifference::Unavailable,"bounded metadata admission escaped");
    std::cout<<"[Terrain:RegionalReads] Owned positive/negative/ABA/physical/override record controls PASS\n";
    return 0;
}catch(const std::exception&Error){std::cerr<<"[Terrain:RegionalReads] "<<Error.what()<<'\n';return 1;}
