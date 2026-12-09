#pragma once
struct SourceAdmissionEnvironment {
    const char*Name;std::optional<std::string>Saved;
    static int Set(const char*Name,const char*Value){
#ifdef _WIN32
        return _putenv_s(Name,Value?Value:"");
#else
        return Value?setenv(Name,Value,1):unsetenv(Name);
#endif
    }
    SourceAdmissionEnvironment(const char*N,bool Enabled):Name(N){
        if(const auto*V=std::getenv(Name))Saved=V;
        Require(Set(Name,Enabled?"Enabled":nullptr)==0,"source fixture environment");
    }
    ~SourceAdmissionEnvironment(){Set(Name,Saved?Saved->c_str():nullptr);}
};
void SourceSharedReadSemanticFence() {
    SourceAdmissionEnvironment BorrowMode("GARGANTUAN_TERRAIN_BORROW_ADMISSION_SLOT",true);
    SourceAdmissionEnvironment SharedMode("GARGANTUAN_TERRAIN_SOURCE_SHARED_READS",true);
    constexpr ProjectId Project{{8,6,9,8}};const ChunkKey B{2,0,0};
    const Sample Solid{-1024,1};Field Author;Archive Files;
    Take(Author.Commit(Change(Author,{66,2,2},Solid)));
    const auto Capture=Take(CaptureTerrain(Author,Project,GetTerrainDatasetId(Project)));Files.Add(Capture);
    const auto Manifest=Take(DecodeTerrainManifest(*Files.Files.at({TerrainArtifactPurpose::Manifest,Capture.ManifestDigest}),Project,GetTerrainDatasetId(Project)));
    Fixture F(Take(RegionSource::Create(Definition(RegionSourceKind::Authored),Manifest,Files.Reader())));
    const auto Ticket=Take(F.Runtime->Submit(std::vector{SampleWrite{{2,2,2},Solid}}));
    F.Areas={Area(B)};
    Until([&]{F.Persistence->Pump();Require(F.Residency->SetDemand(F.Areas),"generic fence demand");F.Residency->Step();return F.Residency->GetPhysicalInfo().Admitting==1;});
    Require(F.Runtime->GetEditResourceInfo().PendingEdits==1&&!F.Residency->Covers(Area(B))&&F.Storage.GetRevision()==0,
        "shared-read optimization bypassed ordinary semantic dependency ordering");
    Require(F.Runtime->Cancel(Ticket),"cancel actual semantic fixture before publication");
    F.Ready(B);F.Empty();
    Require(Take(F.Storage.Read({2,2,2}))==AirSample,"canceled semantic control invented a commit");
}
void BorrowedSourceAdmissions(bool Enabled,bool Intersect=false,bool Pressure=false,bool Shared=false,bool Hazard=false) {
    SourceAdmissionEnvironment BorrowMode("GARGANTUAN_TERRAIN_BORROW_ADMISSION_SLOT",Enabled);
    SourceAdmissionEnvironment SharedMode("GARGANTUAN_TERRAIN_SOURCE_SHARED_READS",Shared);
    constexpr ProjectId Project{{8,6,9,7}};
    const ChunkKey A{0,0,0},B{Hazard?1:Intersect?2:10,0,0},C{20,0,0};
    const SamplePoint AP{2,2,2},BP{B.X*32+2,2,2},CP{C.X*32+2,2,2};
    const Sample Solid{-1024,1};Field Author;Archive Files;
    for(auto P:{AP,BP,CP})Take(Author.Commit(Change(Author,P,Solid)));
    const auto Capture=Take(CaptureTerrain(Author,Project,GetTerrainDatasetId(Project)));Files.Add(Capture);
    const auto Manifest=Take(DecodeTerrainManifest(*Files.Files.at({TerrainArtifactPurpose::Manifest,Capture.ManifestDigest}),Project,GetTerrainDatasetId(Project)));
    Fixture F(Take(RegionSource::Create(Definition(RegionSourceKind::Authored),Manifest,Files.Reader())));
    F.Areas={Area(A),Area(B),Area(C)};
    const auto SourceRevision=F.Source->GetRevision();
    // Real native tickets stay uncollected while three decoded leaves compete.
    Until([&]{F.Persistence->Pump();Require(F.Residency->SetDemand(F.Areas),"borrow demand");F.Residency->Step();
        return F.Residency->GetPhysicalInfo().Admitting==3;});
    const auto Expected=Enabled&&!Hazard&&(!Intersect||Shared)?2u:1u;
    Require(F.Runtime->GetEditResourceInfo().PendingEdits==Expected,"borrowed admission role/dependency gate");
    for(unsigned I=0;I<8;++I){F.Residency->Step();Require(F.Runtime->GetEditResourceInfo().PendingEdits==Expected,"borrow exceeded bounded pending slots");}
    Require(F.Storage.GetRevision()==0&&!F.Residency->Covers(Area(A))&&!F.Residency->Covers(Area(B)),"preparation granted early physical authority");
    Require(!F.Residency->Consume({UINT64_MAX,EditStatus::Committed,0}),"foreign receipt stole borrowed owner");
    if(Pressure){
        Require(Expected==2&&F.Runtime->Cancel(1)&&F.Runtime->Cancel(2),"cancel both actual borrowed jobs before pressure stimulus");
        std::map<EditTicket,EditReceipt>Stopped;
        Until([&]{for(const auto&R:F.Runtime->Poll())Stopped.emplace(R.Ticket,R);return Stopped.size()==2;});
        Require(Stopped.at(1).Status==EditStatus::Canceled&&Stopped.at(2).Status==EditStatus::Canceled&&F.Storage.GetRevision()==0,
            "borrowed pressure fixture must drain without any fabricated commit");
        auto Denied=Stopped.at(1);Denied.Status=EditStatus::FieldBytesExceeded;
        Require(F.Residency->Consume(Denied),"borrowed capacity receipt lost owner");
        for(unsigned I=0;I<8;++I){F.Residency->Step();Require(!F.Runtime->GetEditResourceInfo().PendingEdits,"third source refilled around borrowed serial retry barrier");}
        Require(F.Residency->Consume(Stopped.at(2)),"borrowed canceled peer lost owner");
        Require(F.Runtime->GetEditResourceInfo().PendingEdits==1,"borrowed peer drain failed to reserve one serial retry");
    }
    if(Shared&&!Pressure&&!Hazard){
        F.Ready(A);F.Ready(B);
        Require(Take(F.Storage.Read(AP))==Solid&&Take(F.Storage.Read(BP))==Solid&&F.Residency->GetPhysicalInfo().Failures==0,
            "shared readonly halo failed exact independent physical publication");
    }
    F.Areas={Area(C)};Require(F.Residency->SetDemand(F.Areas),"borrow reversal demand");F.Residency->Step();
    Require(F.Runtime->GetEditResourceInfo().PendingEdits<=2,"late retirement expanded pending slots");
    F.Ready(C);F.Empty();
    Require(F.Source->GetRevision()==SourceRevision&&Take(F.Storage.Read(AP))==AirSample&&Take(F.Storage.Read(BP))==AirSample,
        "borrow drain changed canonical content or left retired samples");
    std::cout<<"[Terrain:BorrowedAdmission] Enabled="<<Enabled<<" Intersect="<<Intersect<<" Pressure="<<Pressure<<" Shared="<<Shared<<" Hazard="<<Hazard<<" Pending="<<Expected<<" exact dependency/readiness/reversal/drain PASS\n";
}
