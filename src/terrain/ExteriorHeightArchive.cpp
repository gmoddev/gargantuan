// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#include "gargantuan/terrain/ExteriorHeightArchive.hpp"
#include <algorithm>
#include <bit>
#include <cmath>
#include <new>

namespace gargantuan::terrain {
    namespace {
        using Error=ExteriorHeightError;
        using Bytes=std::vector<std::uint8_t>;
        constexpr std::uint32_t ManifestMagic=0x314d4847; // GHM1
        constexpr std::uint32_t PatchMagic=0x31504847; // GHP1
        void Put(Bytes&Out,std::uint64_t Value,unsigned Count){
            for(unsigned Index=0;Index<Count;++Index)Out.push_back(std::uint8_t(Value>>(8*Index)));
        }
        std::uint64_t Get(std::span<const std::uint8_t>In,std::size_t&At,unsigned Count){
            std::uint64_t Value{};for(unsigned Index=0;Index<Count;++Index)Value|=std::uint64_t(In[At++])<<(8*Index);return Value;
        }
        void PutId(Bytes&Out,AssetContentId Id){Out.insert(Out.end(),Id.Bytes.begin(),Id.Bytes.end());}
        AssetContentId GetId(std::span<const std::uint8_t>In,std::size_t&At){
            AssetContentId Id;std::copy_n(In.begin()+At,32,Id.Bytes.begin());At+=32;return Id;
        }
        void PutKey(Bytes&Out,ExteriorHeightKey Key){
            Put(Out,std::bit_cast<std::uint64_t>(Key.X),8);Put(Out,std::bit_cast<std::uint64_t>(Key.Z),8);Put(Out,Key.Level,4);
        }
        ExteriorHeightKey GetKey(std::span<const std::uint8_t>In,std::size_t&At,bool&Valid){
            ExteriorHeightKey Key;Key.X=std::bit_cast<std::int64_t>(Get(In,At,8));Key.Z=std::bit_cast<std::int64_t>(Get(In,At,8));
            const auto Level=Get(In,At,4);Valid=Level<=6;Key.Level=std::uint8_t(Level);return Key;
        }
        bool ValidArchive(const ExteriorHeightArchive&Value){
            if(!Value.CanonicalBinding.IsValid()||!Value.DefinitionBinding.IsValid()||Value.Entries.size()>MaximumExteriorHeightArchiveEntries)return false;
            std::optional<ExteriorHeightKey>Previous;
            for(const auto&Entry:Value.Entries){
                if(!Entry.Key.IsValid()||!Entry.Digest.IsValid()||Entry.ByteCount!=ExteriorHeightPatchBytes||
                    (Previous&&!( *Previous<Entry.Key)))return false;
                Previous=Entry.Key;
            }
            return true;
        }
    }
    std::size_t ExteriorHeightArchive::GetClosureBytes()const noexcept{
        return ExteriorHeightArchiveHeaderBytes+Entries.size()*(ExteriorHeightArchiveEntryBytes+ExteriorHeightPatchBytes);
    }
    std::size_t ExteriorHeightArchive::GetResidentBytes()const noexcept{
        return sizeof(*this)+Entries.capacity()*sizeof(ExteriorHeightArchiveEntry);
    }
    std::expected<AssetContentId,Error>BindExteriorHeightArchive(AssetContentId Canonical,GridSpec Grid,const ExteriorHeightDefinition&Definition)try{
        if(Definition.Provider!=ExteriorHeightProvider::Baked||!Definition.IsValid(Grid))return std::unexpected(Error::Invalid);
        auto Metadata=Definition;
        // Fixed, domain-specific marker replaces the final content address only
        // for this independent metadata hash. It is never used as an artifact ID.
        constexpr std::string_view Marker="ExteriorHeightArchiveMetadataV1";
        Metadata.Manifest=AssetContentId::Hash(std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(Marker.data()),Marker.size()));
        return BindExteriorHeight(Canonical,Grid,Metadata);
    }catch(const std::bad_alloc&){return std::unexpected(Error::AllocationFailure);}
    std::expected<Bytes,Error>EncodeExteriorHeightArchive(const ExteriorHeightArchive&Archive)try{
        if(!ValidArchive(Archive))return std::unexpected(Error::Invalid);
        Bytes Out;Out.reserve(ExteriorHeightArchiveHeaderBytes+Archive.Entries.size()*ExteriorHeightArchiveEntryBytes);
        Put(Out,ManifestMagic,4);Put(Out,1,4);PutId(Out,Archive.CanonicalBinding);PutId(Out,Archive.DefinitionBinding);Put(Out,Archive.Entries.size(),4);
        for(const auto&Entry:Archive.Entries){PutKey(Out,Entry.Key);Put(Out,Entry.ByteCount,4);PutId(Out,Entry.Digest);}
        return Out;
    }catch(const std::bad_alloc&){return std::unexpected(Error::AllocationFailure);}
    std::expected<ExteriorHeightArchive,Error>DecodeExteriorHeightArchive(std::span<const std::uint8_t>In,AssetContentId Canonical,
        GridSpec Grid,const ExteriorHeightDefinition&Definition,std::stop_token Stop)try{
        if(In.size()<ExteriorHeightArchiveHeaderBytes||In.size()>MaximumExteriorHeightArchiveBytes)return std::unexpected(Error::Corrupt);
        std::size_t At{};
        if(Get(In,At,4)!=ManifestMagic||Get(In,At,4)!=1)return std::unexpected(Error::Corrupt);
        ExteriorHeightArchive Out;Out.CanonicalBinding=GetId(In,At);Out.DefinitionBinding=GetId(In,At);
        const auto Count=Get(In,At,4);
        if(Count>MaximumExteriorHeightArchiveEntries||In.size()!=ExteriorHeightArchiveHeaderBytes+Count*ExteriorHeightArchiveEntryBytes)return std::unexpected(Error::Corrupt);
        const auto Binding=BindExteriorHeightArchive(Canonical,Grid,Definition);
        if(!Binding)return std::unexpected(Binding.error());
        if(Out.CanonicalBinding!=Canonical||Out.DefinitionBinding!=*Binding)return std::unexpected(Error::Stale);
        if(AssetContentId::Hash(In)!=Definition.Manifest)return std::unexpected(Error::Corrupt);
        Out.Entries.reserve(Count);
        for(std::size_t Index=0;Index<Count;++Index){
            if(Stop.stop_requested())return std::unexpected(Error::Canceled);
            bool Valid;auto Key=GetKey(In,At,Valid);auto Size=Get(In,At,4);auto Digest=GetId(In,At);
            if(!Valid)return std::unexpected(Error::Corrupt);
            Out.Entries.push_back({Key,Digest,std::uint32_t(Size)});
        }
        if(!ValidArchive(Out))return std::unexpected(Error::Corrupt);return Out;
    }catch(const std::bad_alloc&){return std::unexpected(Error::AllocationFailure);}
    std::expected<Bytes,Error>EncodeExteriorHeightPatch(ExteriorHeightKey Key,const ExteriorHeightPayload&Payload)try{
        AssetContentId Placeholder;Placeholder.Bytes[0]=1;
        const ExteriorHeightRequest Request{Key,Placeholder,Placeholder,Placeholder,1,1};
        auto Frame=EncodeExteriorHeight(Request,Payload);if(!Frame)return std::unexpected(Frame.error());
        Bytes Out;Out.reserve(ExteriorHeightPatchBytes);Put(Out,PatchMagic,4);Put(Out,1,4);PutKey(Out,Key);
        Put(Out,std::bit_cast<std::uint64_t>(Payload.MaximumError==0?0.:Payload.MaximumError),8);
        Out.insert(Out.end(),Frame->begin()+156,Frame->end());return Out;
    }catch(const std::bad_alloc&){return std::unexpected(Error::AllocationFailure);}
    std::expected<ExteriorHeightPayload,Error>DecodeExteriorHeightPatch(std::span<const std::uint8_t>In,ExteriorHeightKey Expected,
        const ExteriorHeightDefinition&Definition,GridSpec Grid,std::stop_token Stop){
        if(!Expected.IsValid()||!Definition.IsValid(Grid))return std::unexpected(Error::Invalid);
        if(In.size()!=ExteriorHeightPatchBytes)return std::unexpected(Error::Corrupt);
        std::size_t At{};
        if(Get(In,At,4)!=PatchMagic||Get(In,At,4)!=1)return std::unexpected(Error::Corrupt);
        bool Valid;const auto Key=GetKey(In,At,Valid);if(!Valid||Key!=Expected)return std::unexpected(Error::Stale);
        ExteriorHeightPayload Out;Out.MaximumError=std::bit_cast<double>(Get(In,At,8));
        if(!std::isfinite(Out.MaximumError)||Out.MaximumError<0||Out.MaximumError>GetExteriorHeightError(Definition,Grid,Key.Level))return std::unexpected(Error::Corrupt);
        for(auto&Node:Out.Nodes){
            if(Stop.stop_requested())return std::unexpected(Error::Canceled);
            Node.Height=std::bit_cast<double>(Get(In,At,8));Node.Material=std::uint32_t(Get(In,At,4));
            if(!std::isfinite(Node.Height)||Node.Height<Definition.MinimumY||Node.Height>Definition.MaximumY||!Node.Material)return std::unexpected(Error::Corrupt);
        }
        std::copy_n(In.begin()+At,Out.Cells.size(),Out.Cells.begin());
        if(std::ranges::any_of(Out.Cells,[](auto Value){return Value>1;}))return std::unexpected(Error::Corrupt);
        // Palette, finite-domain support and closed-shell checks are applied by
        // the common GEH1 admission decoder after reframing the current request.
        return Out;
    }
}
