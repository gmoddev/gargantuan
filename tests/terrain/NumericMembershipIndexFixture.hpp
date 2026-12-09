#pragma once

void NumericMembershipIndexControl(){
    using Cuts=std::map<VisualTileKey,std::vector<VisualCoverageBox>>;
    const auto Map=[](const auto&Keys){Cuts R;for(const auto&K:Keys)R.emplace(K,std::vector<VisualCoverageBox>{});return R;};
    {
        ExteriorVolumePlan Before,Next;Before.Leaves={{0,0,0,0}};
        const auto Old=Map(Before.Leaves),New=Map(Next.Leaves);const VisualTileKey H{0,0,0,0,VisualTileKind::ExteriorHeight};
        Require(SourceNumericVolumeMembershipAffects(H,{},&Before,Old,Next,New,{}),"removed L0 core contact must wake even with no domains");
        Require(SourceNumericVolumeMembershipAffects(H,{},nullptr,New,Before,Old,{}),"added L0 core contact must wake even with no domains");
        Before.Leaves={{0,100,0,1}};Before.Domains={{{0,0,0},{64,32,64}}};Next=Before;
        const auto Both=Map(Before.Leaves);
        const std::array<SampleBox,1>Changed{{{{0,0,0},{64,32,64}}}};
        Require(!SourceNumericVolumeMembershipAffects(H,{},&Before,Both,Next,Both,Changed),"XZ contact cannot erase the original all-Y volume/domain test");
        Before.Domains={{{0,6400,0},{64,6464,64}}};Next=Before;
        Require(SourceNumericVolumeMembershipAffects(H,{},&Before,Both,Next,Both,Before.Domains),"changed domain must wake an unchanged volume membership");
    }
    ExteriorVolumePlan Before,Next;
    for(int Z=-8;Z<8;++Z)for(int X=-8;X<8;++X)
        Before.Domains.push_back({{X*32,(X+Z)%3*32,Z*32},{X*32+32,(X+Z)%3*32+64,Z*32+32}});
    // Unequal/overlapping boxes exercise prefix maxima and closed boundaries.
    Before.Domains.push_back({{-900,-64,-17},{901,64,18}});Next.Domains=Before.Domains;
    Next.Domains.erase(Next.Domains.begin()+9);Next.Domains.push_back({{-1024,-96,64},{-960,96,128}});
    for(int N=0;N<96;++N)Before.Leaves.push_back({N%16-8,N%3-1,N/16-3,std::uint8_t(N%3)});
    Next.Leaves=Before.Leaves;Next.Leaves.erase(Next.Leaves.begin()+7);Next.Leaves.push_back({-30,0,2,0});
    const auto Old=Map(Before.Leaves),New=Map(Next.Leaves);
    std::vector<SampleBox>Changed=Before.Domains;Changed.insert(Changed.end(),Next.Domains.begin(),Next.Domains.end());
    std::vector<VisualTileKey>Targets;
    for(int N=0;N<192;++N)Targets.push_back({N%24-12,(N%5-2)*10000,N/24-4,std::uint8_t(N%4),VisualTileKind::ExteriorHeight});
    auto Indices=std::make_unique<SourceNumericMembershipIndices>();
    (*Indices)[0].Capture(Before.Domains);(*Indices)[1].Capture(Next.Domains);(*Indices)[2].Capture(Changed);
    std::size_t Checks{},Wakes{};
    for(std::int8_t Shift=-1;Shift<=1;++Shift)for(const auto Target:Targets){
        const auto A=SourceNumericVolumeMembershipAffects(Target,{Shift},&Before,Old,Next,New,Changed);
        const auto B=SourceNumericVolumeMembershipAffects(Target,{Shift},&Before,Old,Next,New,Changed,Indices.get());
        Require(A==B,"indexed membership changed an exact wake target");++Checks;Wakes+=A;
    }
    auto Overflow=Changed;while(Overflow.size()<=SourceVisualQueryDomains::MaximumDomains)Overflow.push_back(Changed[Overflow.size()%Changed.size()]);
    (*Indices)[2].Capture(Overflow);Require(!(*Indices)[2].Indexed,"oversized changed domains must retain exhaustive fallback");
    for(const auto Target:Targets){
        const auto A=SourceNumericVolumeMembershipAffects(Target,{},&Before,Old,Next,New,Overflow);
        Require(A==SourceNumericVolumeMembershipAffects(Target,{},&Before,Old,Next,New,Overflow,Indices.get()),"overflow truncated a changed-domain wake");
        Require(A==SourceNumericVolumeMembershipAffects(Target,{},&Before,Old,Next,New,Changed,Indices.get()),"foreign span used a borrowed index as authority");
    }
    (*Indices)[2].Capture(Changed);
    const auto Run=[&](const SourceNumericMembershipIndices*Index){
        const auto Start=std::chrono::steady_clock::now();std::uint64_t Digest{};
        for(unsigned Repeat=0;Repeat<2;++Repeat)for(const auto Target:Targets)
            Digest=Digest*131+SourceNumericVolumeMembershipAffects(Target,{},&Before,Old,Next,New,Changed,Index);
        return std::pair{Digest,std::chrono::duration<double>(std::chrono::steady_clock::now()-Start).count()};
    };
    const auto A=Run(nullptr),B=Run(Indices.get()),C=Run(Indices.get()),D=Run(nullptr);
    Require(A.first==B.first&&A.first==C.first&&A.first==D.first,"same-binary numerical membership digest changed");
    std::cout<<"[Terrain:NumericMembershipIndex] ExactChecks="<<Checks<<" Wakes="<<Wakes<<" Workspace="<<SourceNumericMembershipIndexBytes
        <<" ExhaustiveSeconds="<<(A.second+D.second)/2<<" IndexedSeconds="<<(B.second+C.second)/2
        <<" same-binary ABBA; no gameplay/frame-time claim PASS\n";
}
