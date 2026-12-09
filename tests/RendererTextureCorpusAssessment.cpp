// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
// Explicit-argument CPU assessment only. No GPU/device, publication, asset
// registry mutation, creator import or universal image-quality threshold.
#include "gargantuan/assets/PreparedTextureCooker.hpp"
#include "assets/AssetImporter.hpp"
#include "third_party/bc7decomp/bc7decomp.h"
#include <SDL3/SDL.h>
#include <SDL3_image/SDL_image.h>
#include <nlohmann/json.hpp>
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <set>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace {
	using namespace gargantuan;
	using Json=nlohmann::ordered_json;
	using Clock=std::chrono::steady_clock;
	using Bytes=std::vector<std::uint8_t>;
	using Semantic=RenderPreparedTextureSemantic;
	namespace Fs=std::filesystem;
	void Require(bool Condition,const std::string &Message) { if (!Condition) throw std::runtime_error(Message); }
	double Milliseconds(Clock::time_point Start,Clock::time_point End) {return std::chrono::duration<double,std::milli>(End-Start).count();}
	std::string Digest(std::span<const std::uint8_t> Data) {return AssetContentId::Hash(Data).ToString();}
	std::string Digest(const RenderTextureDigest &Value) {return AssetContentId{Value}.ToString();}
	Bytes Read(const Fs::path &Path,std::uint64_t Maximum) {
		Require(Fs::is_regular_file(Path),"Input is not a regular file: "+Path.string());
		const auto Size=Fs::file_size(Path);Require(Size && Size<=Maximum,"Bounded input size denied: "+Path.string());
		std::ifstream Stream(Path,std::ios::binary);Require(bool(Stream),"Cannot open input: "+Path.string());
		Bytes Result(static_cast<std::size_t>(Size));Stream.read(reinterpret_cast<char*>(Result.data()),static_cast<std::streamsize>(Result.size()));
		Require(Stream.gcount()==static_cast<std::streamsize>(Result.size()) && Stream.peek()==std::char_traits<char>::eof(),"Input changed size while reading");
		return Result;
	}
	void Write(const Fs::path &Path,std::span<const std::uint8_t> Data) {
		std::ofstream Stream(Path,std::ios::binary);Require(bool(Stream),"Cannot create output: "+Path.string());
		Stream.write(reinterpret_cast<const char*>(Data.data()),static_cast<std::streamsize>(Data.size()));Stream.close();
		Require(bool(Stream),"Output write failed: "+Path.string());
	}
	void WriteJson(const Fs::path &Path,const Json &Value) {
		const auto Text=Value.dump(2)+'\n';Write(Path,{reinterpret_cast<const std::uint8_t*>(Text.data()),Text.size()});
	}
	bool Within(const Fs::path &Root,const Fs::path &Path) {
		const auto Relative=Path.lexically_relative(Root);
		return !Relative.empty() && !Relative.is_absolute() && *Relative.begin()!=Fs::path("..");
	}
	struct Input {
		std::string_view Id,RelativePath;
		Semantic Meaning;
		unsigned Quality;
	};
	constexpr std::array Inputs{
		Input{"GrassColorQ1","Assets/TerrainPaletteSources/Grass008/Grass008_2K-PNG_Color.png",Semantic::SrgbColor,1},
		Input{"RockColorQ1","Assets/TerrainPaletteSources/rock_face_03/Diffuse.png",Semantic::SrgbColor,1},
		Input{"MossyColorQ1","Assets/TerrainPaletteSources/mossy_rock/Diffuse.png",Semantic::SrgbColor,1},
		Input{"RockRoughnessQ1","Assets/TerrainPaletteSources/rock_face_03/Rough.png",Semantic::LinearData,1},
		Input{"RockNormalQ1","Assets/TerrainPaletteSources/rock_face_03/nor_gl.png",Semantic::NormalRgb,1},
		Input{"RockColorQ4","Assets/TerrainPaletteSources/rock_face_03/Diffuse.png",Semantic::SrgbColor,4},
		Input{"RockRoughnessQ4","Assets/TerrainPaletteSources/rock_face_03/Rough.png",Semantic::LinearData,4}
	};
	const Input &GetInput(const std::string &Id) {
		for (const auto &Value:Inputs) if (Value.Id==Id) return Value;
		throw std::runtime_error("Unrecognized fixed corpus entry: "+Id);
	}
	std::uint32_t BigEndian(const Bytes &Data,unsigned At) {
		return (std::uint32_t(Data[At])<<24)|(std::uint32_t(Data[At+1])<<16)|(std::uint32_t(Data[At+2])<<8)|Data[At+3];
	}
	Json Header(const Bytes &Data) {
		constexpr std::array<std::uint8_t,8> Signature{137,80,78,71,13,10,26,10};
		Require(Data.size()>=33 && std::equal(Signature.begin(),Signature.end(),Data.begin()) && BigEndian(Data,8)==13 &&
			std::memcmp(Data.data()+12,"IHDR",4)==0,"Expected bounded PNG with IHDR first");
		Require(BigEndian(Data,16)==2048 && BigEndian(Data,20)==2048,"Corpus accepts only retained2048x2048 originals");
		return {{"Width",2048},{"Height",2048},{"BitDepth",Data[24]},{"ColorType",Data[25]}};
	}
	std::shared_ptr<const Bytes> Decode(const Bytes &Png,Json &Info) {
		auto *Io=SDL_IOFromConstMem(Png.data(),Png.size());Require(Io!=nullptr,SDL_GetError());
		const std::unique_ptr<SDL_Surface,decltype(&SDL_DestroySurface)> Source(IMG_LoadTyped_IO(Io,true,"PNG"),SDL_DestroySurface);
		Require(Source!=nullptr,SDL_GetError());Require(Source->w==2048 && Source->h==2048,"Decoded PNG dimensions disagree with preflight");
		Info["DecoderSurfacePixelFormat"]=static_cast<std::uint32_t>(Source->format);
		const std::unique_ptr<SDL_Surface,decltype(&SDL_DestroySurface)> Rgba(SDL_ConvertSurface(Source.get(),SDL_PIXELFORMAT_RGBA32),SDL_DestroySurface);
		Require(Rgba && Rgba->pixels && Rgba->pitch>=2048*4,"RGBA32 surface conversion failed");
		auto Result=std::make_shared<Bytes>(2048ull*2048*4);
		const bool Locked=SDL_MUSTLOCK(Rgba.get());if (Locked) Require(SDL_LockSurface(Rgba.get()),SDL_GetError());
		for (unsigned Row=0;Row<2048;++Row) std::memcpy(Result->data()+std::size_t(Row)*2048*4,
			static_cast<const std::uint8_t*>(Rgba->pixels)+std::size_t(Row)*Rgba->pitch,2048*4);
		if (Locked) SDL_UnlockSurface(Rgba.get());
		Info["Conversion"]="Pinned SDL_image decode then SDL_PIXELFORMAT_RGBA32; metrics begin at this8-bit reference";
		Info["Original16To8PrecisionLossMeasured"]=false;
		return Result;
	}
	Bytes DecodeMip(const RenderPreparedTextureView &View,unsigned Level) {
		const auto &Mip=View.Mips.at(Level);Bytes Result(std::size_t(Mip.Width)*Mip.Height*4);
		Require(View.Storage==RenderPreparedTextureStorage::Bc7RgbaUnorm || View.Storage==RenderPreparedTextureStorage::Bc7RgbaSrgb,"Expected BC7 corpus payload");
		for (unsigned Y=0;Y<Mip.Height;Y+=4) for (unsigned X=0;X<Mip.Width;X+=4) {
			std::array<bc7decomp::color_rgba,16> Block;
			Require(bc7decomp::unpack_bc7(View.Bytes->data()+Mip.Offset+((Y/4)*((Mip.Width+3)/4)+X/4)*16,Block.data()),"Undecodable corpus block");
			for (unsigned BY=0;BY<4 && Y+BY<Mip.Height;++BY) for (unsigned BX=0;BX<4 && X+BX<Mip.Width;++BX)
				std::copy_n(Block[BY*4+BX].m_comps,4,Result.data()+((std::size_t(Y+BY)*Mip.Width)+X+BX)*4);
		}
		return Result;
	}
	double Linear(double Value) {return Value<=.04045?Value/12.92:std::pow((Value+.055)/1.055,2.4);}
	struct ErrorAccumulator {
		double Maximum=0,Absolute=0,Signed=0,Squared=0;std::uint64_t Count=0;
		void Add(double Actual,double Reference) {
			const auto Error=Actual-Reference;Maximum=std::max(Maximum,std::abs(Error));Absolute+=std::abs(Error);Signed+=Error;Squared+=Error*Error;++Count;
		}
		Json Finish(double Peak) const {
			Require(Count!=0,"Empty error accumulator");const auto Mse=Squared/Count;
			return {{"Samples",Count},{"MaximumAbsolute",Maximum},{"MeanAbsolute",Absolute/Count},{"MeanSigned",Signed/Count},
				{"Rmse",std::sqrt(Mse)},{"Psnr",Mse==0?Json("Infinity"):Json(10*std::log10(Peak*Peak/Mse))}};
		}
	};
	Json Errors(std::span<const std::uint8_t> Actual,std::span<const std::uint8_t> Reference,bool Srgb) {
		Require(Actual.size()==Reference.size() && !Actual.empty() && Actual.size()%4==0,"Metric array dimensions differ");
		std::array<ErrorAccumulator,4> Code;std::array<ErrorAccumulator,3> Light;
		std::uint64_t ReferenceCoverage=0,DecodedCoverage=0;
		for (std::size_t At=0;At<Actual.size();At+=4) {
			for (unsigned Channel=0;Channel<4;++Channel) {
				Code[Channel].Add(Actual[At+Channel],Reference[At+Channel]);
				if (Srgb && Channel<3) Light[Channel].Add(Linear(Actual[At+Channel]/255.),Linear(Reference[At+Channel]/255.));
			}
			ReferenceCoverage+=Reference[At+3]>=128;DecodedCoverage+=Actual[At+3]>=128;
		}
		Json Result{{"RgbaCode8",Json::array()},{"Alpha128ReferenceCount",ReferenceCoverage},{"Alpha128DecodedCount",DecodedCoverage},
			{"Alpha128Scope","Diagnostic only; not authored MASK cutoff/constant-alpha/wrap coverage acceptance"}};
		for (const auto &Value:Code) Result["RgbaCode8"].push_back(Value.Finish(255));
		if (Srgb) {Result["LinearLightRgb"]=Json::array();for (const auto &Value:Light) Result["LinearLightRgb"].push_back(Value.Finish(1));}
		return Result;
	}
	Json NormalErrors(std::span<const std::uint8_t> Actual,std::span<const std::uint8_t> Reference) {
		std::vector<double> Angles;Angles.reserve(Actual.size()/4);std::uint64_t ReferenceZero=0,DecodedZero=0;double Sum=0,Squared=0;
		for (std::size_t At=0;At<Actual.size();At+=4) {
			std::array<double,3> A{},B{};double LA=0,LB=0,Dot=0;
			for (unsigned C=0;C<3;++C) {A[C]=Actual[At+C]/255.*2-1;B[C]=Reference[At+C]/255.*2-1;LA+=A[C]*A[C];LB+=B[C]*B[C];Dot+=A[C]*B[C];}
			ReferenceZero+=LB<=1e-12;DecodedZero+=LA<=1e-12;if (LA<=1e-12 || LB<=1e-12) continue;
			const auto Degrees=std::acos(std::clamp(Dot/std::sqrt(LA*LB),-1.,1.))*180./std::acos(-1.);
			Angles.push_back(Degrees);Sum+=Degrees;Squared+=Degrees*Degrees;
		}
		std::ranges::sort(Angles);Json Result{{"ValidSamples",Angles.size()},{"ReferenceZeroVectors",ReferenceZero},{"DecodedZeroVectors",DecodedZero},
			{"ZeroPolicy","Exclude either-zero pairs from angles; counts explicit"},{"Scope","NormalRgb helper/BC7 assessment only; no rendered-normal/BC5 acceptance"}};
		if (!Angles.empty()) {
			const auto Quantile=[&](double Q){return Angles[std::min(Angles.size()-1,static_cast<std::size_t>(std::ceil(Q*Angles.size())-1))];};
			Result["MeanDegrees"]=Sum/Angles.size();Result["RmsDegrees"]=std::sqrt(Squared/Angles.size());
			Result["P95Degrees"]=Quantile(.95);Result["P99Degrees"]=Quantile(.99);Result["MaximumDegrees"]=Angles.back();
		}
		return Result;
	}
	Json Image(const Fs::path &Output,const std::string &Name,unsigned Width,unsigned Height,std::span<const std::uint8_t> Rgba,bool Alpha) {
		const auto HeaderText=std::string(Alpha?"P5\n":"P6\n")+std::to_string(Width)+' '+std::to_string(Height)+"\n255\n";
		const auto Channels=Alpha?1u:3u;Bytes Payload(HeaderText.begin(),HeaderText.end());const auto Offset=Payload.size();Payload.resize(Offset+std::size_t(Width)*Height*Channels);
		for (std::size_t Pixel=0;Pixel<std::size_t(Width)*Height;++Pixel) {
			if (Alpha) Payload[Offset+Pixel]=Rgba[Pixel*4+3];
			else std::copy_n(Rgba.data()+Pixel*4,3,Payload.data()+Offset+Pixel*3);
		}
		const auto File=Name+(Alpha?"-Alpha.pgm":"-Rgb.ppm");Write(Output/File,Payload);
		return {{"File",File},{"Bytes",Payload.size()},{"Sha256",Digest(Payload)},{"Scope","Exact reference/decoded channel bytes; no grading or aesthetic edit"}};
	}
	Json Recipe(const RenderPreparedTextureRecipe &Value) {
		return {{"SourceSha256",Digest(Value.SourceSha256)},{"CodecSha256",Digest(Value.CodecSha256)},{"SettingsSha256",Digest(Value.SettingsSha256)},
			{"Codec",static_cast<unsigned>(Value.Codec)},{"PreparationVersion",Value.PreparationVersion},{"CodecVersion",Value.CodecVersion},{"Quality",Value.Quality}};
	}
	std::span<const std::uint8_t> RawMip(const RenderPreparedTextureView &View,unsigned Level) {
		const auto &Mip=View.Mips.at(Level);return std::span(*View.Bytes).subspan(Mip.Offset,Mip.Size);
	}
	Json Assess(const Json &Entry,const Fs::path &Root,const Fs::path &Output) {
		const auto &Definition=GetInput(Entry.at("Id").get<std::string>());const auto Source=Fs::canonical(Root/Fs::path(Definition.RelativePath));
		Require(Within(Root,Source),"Fixed source resolves outside explicit corpus root");
		const auto Expected=AssetContentId::Parse(Entry.at("SourceSha256").get<std::string>());Require(Expected.has_value(),"Expected source SHA256 is malformed");
		const auto ReadStart=Clock::now();const auto Png=Read(Source,32ull*1024*1024);
		Require(AssetContentId::Hash(Png)==*Expected,"Frozen source PNG SHA256 mismatch");const auto ReadEnd=Clock::now();
		Json Row{{"Id",Definition.Id},{"Quality",Definition.Quality},{"Semantic",static_cast<unsigned>(Definition.Meaning)},
			{"Source",Source.generic_string()},{"SourceSha256",Expected->ToString()},{"Png",Header(Png)}};
		const auto DecodeStart=Clock::now();const auto Pixels=Decode(Png,Row["Png"]);const auto DecodeEnd=Clock::now();
		Row["Decoded2048Rgba8Sha256"]=Digest(*Pixels);
		if (Entry.contains("DecodedRgbaSha256")) Require(Entry.at("DecodedRgbaSha256")==Row["Decoded2048Rgba8Sha256"],"Frozen decoded-RGBA witness mismatch");
		const std::array Keys{RenderPreparedTextureKey{.Semantic=Definition.Meaning}};
		const auto FilterStart=Clock::now();const auto Full=CookPreparedTextureViews(2048,2048,*Pixels,AssetContentId::Hash(*Pixels).Bytes,Keys,{.CompressBc7=false});
		Require(Full.has_value(),Full?"":Full.error());const auto FilterEnd=Clock::now();const auto &FullView=(*Full)->front();
		const auto BaseSpan=RawMip(FullView,1);auto Base=std::make_shared<const Bytes>(BaseSpan.begin(),BaseSpan.end());
		Require(FullView.Mips[1].Width==1024 && FullView.Mips[1].Height==1024,"Semantic2048 mip1 is not the explicit1024 base");
		const auto CanonicalStart=Clock::now();const auto Canonical=EncodeAssetArtifact(ImportedImage{1024,1024,Base},AssetKind::Image);
		Require(Canonical.has_value(),"Canonical1024 image artifact encoding failed");const auto Content=AssetContentId::Hash(**Canonical);const auto CanonicalEnd=Clock::now();
		const PreparedTextureCookOptions Options{.CompressBc7=true,.IncludeUncompressedFallback=true,.Quality=Definition.Quality};
		const auto CookStart=Clock::now();const auto Cooked=CookPreparedTextureViews(1024,1024,*Base,Content.Bytes,Keys,Options);
		Require(Cooked && (*Cooked)->size()==2,"BC7 plus exact RGBA reference cook failed");const auto CookEnd=Clock::now();
		const auto &Encoded=(*Cooked)->front(),&Reference=(*Cooked)->back();Require(Encoded.Mips.size()+1==FullView.Mips.size(),"Reference full-chain mip counts disagree");
		Row["Canonical1024ContentId"]=Content.ToString();Row["Canonical1024ArtifactSha256"]=Digest(**Canonical);
		Row["Native1024BaseRgba8Sha256"]=Digest(*Base);Row["Bc7Recipe"]=Recipe(Encoded.Recipe);Row["ReferenceRecipe"]=Recipe(Reference.Recipe);
		Row["Bc7PayloadSha256"]=Digest(*Encoded.Bytes);Row["ReferencePayloadSha256"]=Digest(*Reference.Bytes);
		Row["ByteInventory"]={{"PngInput",Png.size()},{"Decoded2048Rgba8",Pixels->size()},{"Reference2048CompleteChain",FullView.Bytes->size()},
			{"Native1024Base",Base->size()},{"Canonical1024Artifact",(*Canonical)->size()},{"Bc7CompleteChain",Encoded.Bytes->size()},
			{"Rgba8CompleteChain",Reference.Bytes->size()},{"PhysicalVram",nullptr},{"ProcessPeakRam",nullptr},
			{"Scope","Separate retained payloads; cooker transient mip chain, decoded current mip, metric scratch and image-write scratch not included in a process peak"}};
		const auto Directory=Output/std::string(Definition.Id);Require(Fs::create_directory(Directory),"Entry output must be fresh");
		const auto PayloadWriteStart=Clock::now();
		Write(Directory/"Canonical1024.gasset",**Canonical);Write(Directory/"PreparedBc7.bin",*Encoded.Bytes);Write(Directory/"ReferenceRgba8.bin",*Reference.Bytes);
		const auto PayloadWriteEnd=Clock::now();
		const auto AssessmentStart=Clock::now();double ImageWriteMs=0;Row["Mips"]=Json::array();
		for (unsigned Level=0;Level<Encoded.Mips.size();++Level) {
			const auto &Mip=Encoded.Mips[Level];const auto Raw=RawMip(Reference,Level),FullRaw=RawMip(FullView,Level+1);
			Require(Raw.size()==FullRaw.size() && std::equal(Raw.begin(),Raw.end(),FullRaw.begin()),"Native reference differs from corresponding semantic2048 chain level");
			const auto Decoded=DecodeMip(Encoded,Level);Json Metrics{{"Level",Level},{"Width",Mip.Width},{"Height",Mip.Height},
				{"Bc7Offset",Mip.Offset},{"Bc7Bytes",Mip.Size},{"Bc7Sha256",Digest(std::span(*Encoded.Bytes).subspan(Mip.Offset,Mip.Size))},
				{"ReferenceRgba8Sha256",Digest(Raw)},{"DecodedBc7Rgba8Sha256",Digest(Decoded)},
				{"ReferenceEquals2048SemanticLevel",Level+1},{"CompressionOnly",Errors(Decoded,Raw,Definition.Meaning==Semantic::SrgbColor)}};
			if (Definition.Meaning==Semantic::NormalRgb) Metrics["NormalAngular"]=NormalErrors(Decoded,Raw);
			const auto WriteStart=Clock::now();Metrics["Images"]=Json::array();const auto Prefix="Mip"+std::to_string(Level);
			for (const bool Alpha:{false,true}) {Metrics["Images"].push_back(Image(Directory,Prefix+"-Reference",Mip.Width,Mip.Height,Raw,Alpha));
				Metrics["Images"].push_back(Image(Directory,Prefix+"-DecodedBc7",Mip.Width,Mip.Height,Decoded,Alpha));}
			ImageWriteMs+=Milliseconds(WriteStart,Clock::now());Row["Mips"].push_back(std::move(Metrics));
		}
		const auto AssessmentEnd=Clock::now();Row["TimingsMs"]={{"InputReadAndHash",Milliseconds(ReadStart,ReadEnd)},
			{"DecodeAndRgba8Conversion",Milliseconds(DecodeStart,DecodeEnd)},{"Semantic2048CompleteReferenceIncludingDecodedDigest",Milliseconds(FilterStart,FilterEnd)},
			{"Canonical1024EncodingAndHash",Milliseconds(CanonicalStart,CanonicalEnd)},{"Cook1024Bc7AndRgbaReference",Milliseconds(CookStart,CookEnd)},
			{"PayloadFileWrites",Milliseconds(PayloadWriteStart,PayloadWriteEnd)},
			{"AssessmentWithMipImages",Milliseconds(AssessmentStart,AssessmentEnd)},{"MipImageWritesAndHashes",ImageWriteMs},
			{"Scope","CPU wall intervals; not isolated encoder/GPU time, runtime frame cost or AssetService warm-cache reuse"}};
		Row["SourceReduction"]={{"Description","1024 base is exact semantic2048 mip1; per-mip metrics compare to same-size reference, never unequal extents"},
			{"Original2048To1024ResizeLossSeparatelyQuantified",false},{"Original16To8PrecisionLossMeasured",false}};
		Require(AssetContentId::Hash(Read(Source,32ull*1024*1024))==*Expected,"Frozen source changed during assessment");
		WriteJson(Directory/"Metrics.json",Row);std::cout<<"[Asset:TextureCorpus] "<<Definition.Id<<" Mips="<<Encoded.Mips.size()<<" Bc7Bytes="<<Encoded.Bytes->size()<<" assessed; no universal quality gate\n";
		return Row;
	}
}

int main(int Count,char **Arguments) {
#ifdef _WIN32
	SetErrorMode(SEM_FAILCRITICALERRORS|SEM_NOGPFAULTERRORBOX|SEM_NOOPENFILEERRORBOX);
#endif
	Fs::path Output;bool OwnOutput=false;Json Report{{"Status","NotStarted"},{"Entries",Json::array()}};
	try {
		Require(Count==3,"Usage: gargantuan_renderer_texture_corpus_assessment manifest.json fresh-output-dir");
		const auto ManifestPath=Fs::canonical(Arguments[1]);const auto ManifestBytes=Read(ManifestPath,64*1024);
		const auto Manifest=Json::parse(ManifestBytes);Require(Manifest.at("Version")==1,"Unsupported assessment manifest version");
		const auto Root=Fs::canonical(Manifest.at("SourceRoot").get<std::string>());Require(Fs::is_directory(Root),"SourceRoot is not a directory");
		const auto &Entries=Manifest.at("Entries");Require(Entries.is_array() && !Entries.empty() && Entries.size()<=Inputs.size(),"Manifest must select1..7 fixed entries");
		std::set<std::string> Unique;for (const auto &Entry:Entries) {const auto Id=Entry.at("Id").get<std::string>();(void)GetInput(Id);Require(Unique.insert(Id).second,"Duplicate fixed entry");}
		Output=Fs::absolute(Arguments[2]).lexically_normal();Require(!Fs::exists(Output),"Assessment output must be fresh; no overwrite or deletion");
		Require(!Within(Root,Fs::weakly_canonical(Output)),"Assessment output cannot alter retained corpus tree");
		Require(Fs::create_directories(Output),"Cannot create fresh assessment output");OwnOutput=true;
		Require(SDL_Init(0),SDL_GetError());struct SdlCleanup{~SdlCleanup(){SDL_Quit();}} Cleanup;
		Report["Status"]="Running";Report["ManifestPath"]=ManifestPath.generic_string();Report["ManifestSha256"]=Digest(ManifestBytes);Report["Manifest"]=Manifest;
		Report["SourceRoot"]=Root.generic_string();Report["CompileSDLVersion"]=SDL_VERSION;Report["RuntimeSDLVersion"]=SDL_GetVersion();
		Report["CompileSDLImageVersion"]=SDL_IMAGE_VERSION;Report["RuntimeSDLImageVersion"]=IMG_Version();
		Report["Scope"]="CPU orthogonal1024 codec assessment over retained2048 originals; no GPU, creator import, existing512/256 scene equivalence, rendered normal/MASK or universal quality acceptance";
		Report["PsnrRepresentation"]="Number for nonzero MSE; string Infinity for exact-zero MSE";WriteJson(Output/"Report.json",Report);
		for (const auto &Entry:Entries) {Report["Entries"].push_back(Assess(Entry,Root,Output));WriteJson(Output/"Report.json",Report);}
		Require(Digest(Read(ManifestPath,64*1024))==Report["ManifestSha256"],"Frozen manifest changed during assessment");
		Report["Status"]="CompletedAssessment_NoQualityVerdict";WriteJson(Output/"Report.json",Report);return 0;
	} catch (const std::exception &Error) {
		std::cerr<<"[Asset:TextureCorpus] "<<Error.what()<<'\n';
		if (OwnOutput) {try {Report["Status"]="Failed";Report["Error"]=Error.what();WriteJson(Output/"Report.json",Report);} catch (...) {}}
		return 1;
	}
}
