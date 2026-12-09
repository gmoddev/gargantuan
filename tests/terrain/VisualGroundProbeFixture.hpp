void VisualGroundProbeControl(){
    auto Vertices=std::make_shared<std::vector<RenderVertex>>();
    for(const glm::vec3 P:std::array{glm::vec3(-2,3,-2),glm::vec3(-1,3,-2),glm::vec3(-2,3,-1),
        glm::vec3(1,3,1),glm::vec3(2,3,1),glm::vec3(1,3,2)})Vertices->push_back(RenderVertex{.Position=P});
    RenderChunk Chunk;Chunk.Resource.Vertices=Vertices;
    Chunk.Resource.Indices=std::make_shared<const std::vector<std::uint32_t>>(std::initializer_list<std::uint32_t>{0,1,2,3,4,5});
    Chunk.Resource.Bounds={glm::vec3(-2,3,-2),glm::vec3(2,3,2)};
    std::size_t Budget=2;const auto Hit=ProbeVisualGround(Chunk,{-1.75,-1.75},Budget);
    Require(Hit.Result==VisualGroundResult::Present&&Hit.Height==3&&Budget==1,"actual triangle support or budget incorrect");
    Budget=2;Require(ProbeVisualGround(Chunk,{0,0},Budget).Result==VisualGroundResult::Absent&&!Budget,
        "bounding box filled an actual hole between triangles");
    Budget=0;Require(ProbeVisualGround(Chunk,{-1.75,-1.75},Budget).Result==VisualGroundResult::Unknown,
        "exhausted diagnostic budget became absence");
    Budget=0;Require(ProbeVisualGround(Chunk,{8,8},Budget).Result==VisualGroundResult::Absent,
        "bounds rejection needed triangle work");
    Chunk.Draw.Item.ModelMatrix[3]=glm::vec4(100,5,-100,1);
    Chunk.Resource.Indices16=std::make_shared<const std::vector<std::uint16_t>>(std::initializer_list<std::uint16_t>{0,1,2,3,4,5});
    Chunk.Resource.Indices.reset();Budget=2;
    const auto Moved=ProbeVisualGround(Chunk,{98.25,-101.75},Budget);
    Require(Moved.Result==VisualGroundResult::Present&&Moved.Height==8,"transformed/16bit render geometry support incorrect");
    for(auto&V:*Vertices)V.Normal=glm::vec3(0,-1,0);
    Budget=2;Require(ProbeVisualGround(Chunk,{98.25,-101.75},Budget).Result==VisualGroundResult::Absent,
        "downward-facing cave ceiling counted as ground support");
    Chunk.Resource.Indices16=std::make_shared<const std::vector<std::uint16_t>>(std::initializer_list<std::uint16_t>{0,1,99});
    Budget=2;Require(ProbeVisualGround(Chunk,{98.25,-101.75},Budget).Result==VisualGroundResult::Unknown,
        "malformed diagnostic geometry became a coverage result");
    std::cout<<"[Terrain:GroundProbe] ActualTriangles/Hole/Translated/16bit/Downward/Budget/Malformed PASS; native committed support, not GPU visibility or collision\n";
#if defined(GARGANTUAN_WORK_TRACE)
    auto Log=std::make_unique<GroundProbeLog>(trace::Owner().Origin,std::filesystem::path(trace::Owner().Path.string()+".BoundedGroundControl.jsonl"));
    const auto Owner=Log->NewOwner();Require(Owner==1&&Log->NewOwner()==2,"diagnostic ordinals alias");
    for(unsigned N=0;N<4097;++N)Log->Append(Owner,{"GroundBoundControl",trace::Now()});
    Require(Log->GetCount()==4096&&Log->GetDropped()==1,"independent ground channel exceeded its fixed cap or hid loss");
    std::cout<<"[Terrain:GroundProbeLog] Fixed4096 MainOnly NoPins Dropped1Explicit PASS\n";
#endif
}
