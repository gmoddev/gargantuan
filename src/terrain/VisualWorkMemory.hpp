#pragma once
#include <algorithm>
#include <memory_resource>

namespace gargantuan::terrain {
    struct VisualWorkLimit{};
    // Operation-local scratch accounting, with no worker pool/cache ownership.
    // Fixed std::vector output allocations are conservatively reserved first;
    // PMR containers debit exact requests, including growth-overlap peaks.
    class VisualWorkMemory final:public std::pmr::memory_resource{
        std::size_t Limit{},Current{},Peak{};
        void*do_allocate(std::size_t Bytes,std::size_t Alignment)override{
            if(Bytes>Limit-Current)throw VisualWorkLimit{};
            auto*Value=std::pmr::new_delete_resource()->allocate(Bytes,Alignment);Current+=Bytes;Peak=std::max(Peak,Current);return Value;
        }
        void do_deallocate(void*Value,std::size_t Bytes,std::size_t Alignment)override{
            std::pmr::new_delete_resource()->deallocate(Value,Bytes,Alignment);Current-=Bytes;
        }
        bool do_is_equal(const std::pmr::memory_resource&Other)const noexcept override{return this==&Other;}
    public:
        explicit VisualWorkMemory(std::size_t Bytes,std::size_t Reserved):Limit(Bytes),Current(Reserved),Peak(Reserved){if(Reserved>Limit)throw VisualWorkLimit{};}
        std::size_t GetPeak()const{return Peak;}
    };
}
