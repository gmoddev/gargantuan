#pragma once

#include <Luau/BytecodeUtils.h>
#include <lobject.h>
#include <cstddef>

namespace gargantuan::ComputeDetail {
    // Exactly the stock functions retained by Vm::Initialize. Unknown/new
    // builtins fail closed. In particular raw access, metatables, vector,
    // integer and math.ldexp do not gain authority through a fastcall.
    inline bool IsComputeBuiltin(unsigned Builtin) noexcept {
        switch(Builtin){
        case LBF_ASSERT:
        case LBF_MATH_ABS:case LBF_MATH_ACOS:case LBF_MATH_ASIN:case LBF_MATH_ATAN2:case LBF_MATH_ATAN:
        case LBF_MATH_CEIL:case LBF_MATH_COSH:case LBF_MATH_COS:case LBF_MATH_DEG:case LBF_MATH_EXP:
        case LBF_MATH_FLOOR:case LBF_MATH_FMOD:case LBF_MATH_FREXP:case LBF_MATH_LOG10:case LBF_MATH_LOG:
        case LBF_MATH_MAX:case LBF_MATH_MIN:case LBF_MATH_MODF:case LBF_MATH_POW:case LBF_MATH_RAD:
        case LBF_MATH_SINH:case LBF_MATH_SIN:case LBF_MATH_SQRT:case LBF_MATH_TANH:case LBF_MATH_TAN:
        case LBF_MATH_CLAMP:case LBF_MATH_SIGN:case LBF_MATH_ROUND:case LBF_MATH_LERP:
        case LBF_MATH_ISNAN:case LBF_MATH_ISINF:case LBF_MATH_ISFINITE:
        case LBF_BIT32_ARSHIFT:case LBF_BIT32_BAND:case LBF_BIT32_BNOT:case LBF_BIT32_BOR:case LBF_BIT32_BXOR:
        case LBF_BIT32_BTEST:case LBF_BIT32_EXTRACT:case LBF_BIT32_LROTATE:case LBF_BIT32_LSHIFT:
        case LBF_BIT32_REPLACE:case LBF_BIT32_RROTATE:case LBF_BIT32_RSHIFT:case LBF_BIT32_COUNTLZ:
        case LBF_BIT32_COUNTRZ:case LBF_BIT32_EXTRACTK:case LBF_BIT32_BYTESWAP:
        case LBF_TYPE:case LBF_TYPEOF:case LBF_TONUMBER:case LBF_TOSTRING:case LBF_SELECT_VARARG:
        case LBF_STRING_BYTE:case LBF_STRING_CHAR:case LBF_STRING_LEN:case LBF_STRING_SUB:
        case LBF_TABLE_INSERT:case LBF_TABLE_UNPACK:
        case LBF_BUFFER_READI8:case LBF_BUFFER_READU8:case LBF_BUFFER_WRITEU8:
        case LBF_BUFFER_READI16:case LBF_BUFFER_READU16:case LBF_BUFFER_WRITEU16:
        case LBF_BUFFER_READI32:case LBF_BUFFER_READU32:case LBF_BUFFER_WRITEU32:
        case LBF_BUFFER_READF32:case LBF_BUFFER_WRITEF32:case LBF_BUFFER_READF64:case LBF_BUFFER_WRITEF64:
            return true;
        default:return false;
        }
    }

    // Called only for a successfully loaded trusted Lua closure, still rooted
    // on its exclusive VM stack, before executing any of its instructions.
    // This reads the pinned Luau layout; it never rewrites bytecode or retains
    // a Proto. The bounded walk uses no heap or cross-module certification.
    inline bool HasComputeBuiltins(const Proto*Function,std::size_t&Remaining,unsigned Depth=0) noexcept {
        if(!Function||Depth>=256||!Remaining||Function->sizecode<0||Function->sizep<0)return false;
        --Remaining;
        const auto Count=static_cast<std::size_t>(Function->sizecode);
        if(Count>Remaining||(!Function->code&&Count)||(!Function->p&&Function->sizep))return false;
        Remaining-=Count;
        for(std::size_t Index=0;Index<Count;){
            const auto Word=Function->code[Index];const auto Op=static_cast<LuauOpcode>(LUAU_INSN_OP(Word));
            if(Op>=LOP__COUNT)return false;
            const auto Length=static_cast<std::size_t>(Luau::getOpLength(Op));
            if(Length>Count-Index||(Luau::isFastCall(Op)&&!IsComputeBuiltin(LUAU_INSN_A(Word))))return false;
            Index+=Length;
        }
        if(static_cast<std::size_t>(Function->sizep)>Remaining)return false;
        for(int Index=0;Index<Function->sizep;++Index)
            if(!HasComputeBuiltins(Function->p[Index],Remaining,Depth+1))return false;
        return true;
    }
}
