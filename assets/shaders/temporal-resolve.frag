#version 450

// Scene-linear native-resolution reconstruction. Independently implemented;
// no vendor/Unity temporal shader is included. Output grid is UNJITTERED.
layout(set = 2, binding = 0) uniform sampler2D CurrentColor;
layout(set = 2, binding = 1) uniform sampler2D CurrentDepth;
layout(set = 2, binding = 2) uniform sampler2D HistoryColor;
layout(set = 2, binding = 3) uniform sampler2D HistoryDepth;
layout(set = 2, binding = 4) uniform sampler2D RejectionMask;
layout(std140, set = 3, binding = 0) uniform TemporalUniforms {
    mat4 InverseCurrentViewProjection;
    mat4 PreviousUnjitteredViewProjection;
    mat4 InversePreviousUnjitteredViewProjection;
    vec4 Dimensions; // width, height, reciprocal width, reciprocal height
    vec4 JitterAndHistory; // actual right/down raster jitter pixels, valid history, max history weight
    vec4 MaskDimensions; // width, height, tile width, unused
} settings;
layout(location = 0) out vec4 ResolvedColor;
layout(location = 1) out float ResolvedDepth;

vec3 FiniteColor(vec3 Value) {
    return clamp(mix(Value, vec3(0), isnan(Value)), vec3(0), vec3(65504));
}
bool Finite4(vec4 Value) { return !any(isnan(Value)) && !any(isinf(Value)); }
vec3 ToYCoCg(vec3 Color) {
    return vec3(dot(Color, vec3(0.25, 0.5, 0.25)), (Color.r-Color.b)*0.5,
        dot(Color,vec3(-0.25,0.5,-0.25)));
}
vec3 FromYCoCg(vec3 Color) {
    return vec3(Color.x+Color.y-Color.z,Color.x+Color.z,Color.x-Color.y-Color.z);
}
vec3 ClipHistory(vec3 Value, vec3 Low, vec3 High) {
    vec3 Center = (Low+High)*0.5;
    vec3 Extent = max((High-Low)*0.5,vec3(0.00001));
    vec3 Delta = Value-Center;
    float Outside = max(max(abs(Delta.x/Extent.x),abs(Delta.y/Extent.y)),abs(Delta.z/Extent.z));
    return Center+Delta/max(Outside,1.0);
}
bool RejectedAt(ivec2 Pixel) {
    // Mask tiles cover unjittered output pixels. Include all tiles touched by
    // the reconstruction footprint; nearest filtering cannot leak a valid mask.
    ivec2 Last = ivec2(settings.MaskDimensions.xy)-1;
    ivec2 Low = clamp((Pixel-ivec2(2))/16,ivec2(0),Last);
    ivec2 High = clamp((Pixel+ivec2(2))/16,ivec2(0),Last);
    return texelFetch(RejectionMask,Low,0).r>0.0
        || texelFetch(RejectionMask,ivec2(High.x,Low.y),0).r>0.0
        || texelFetch(RejectionMask,ivec2(Low.x,High.y),0).r>0.0
        || texelFetch(RejectionMask,High,0).r>0.0;
}

void main() {
    ivec2 Size=ivec2(settings.Dimensions.xy);
    ivec2 Pixel=ivec2(gl_FragCoord.xy);
    vec2 UV=(vec2(Pixel)+0.5)*settings.Dimensions.zw;
    vec2 RasterUV=clamp(UV+settings.JitterAndHistory.xy*settings.Dimensions.zw,
        settings.Dimensions.zw*0.5,vec2(1)-settings.Dimensions.zw*0.5);
    ivec2 RasterPixel=clamp(ivec2(RasterUV*vec2(Size)),ivec2(0),Size-1);
    // A subpixel silhouette alternates covered/uncovered center samples with
    // jitter. Anchor the reconstruction footprint to its nearest foreground,
    // rather than discarding all coverage history whenever its center is sky.
    // Changed/moving representations still reject the whole affected footprint
    // through the owner mask; depth remains required for camera disocclusion.
    float Depth=1.0;
    for (int Y=-1;Y<=1;++Y) for (int X=-1;X<=1;++X) {
        float Candidate=texelFetch(CurrentDepth,
            clamp(RasterPixel+ivec2(X,Y),ivec2(0),Size-1),0).r;
        if (!isnan(Candidate) && !isinf(Candidate) && Candidate>=0.0) Depth=min(Depth,Candidate);
    }
    vec3 Current=FiniteColor(texture(CurrentColor,RasterUV).rgb);
    bool Surface=Depth>=0.0 && Depth<1.0 && !isnan(Depth) && !isinf(Depth);
    if (!Surface) {
        // Entire reconstruction footprint is sky. Existing sky rays are not
        // jittered; retain their exact canonical grid and reject history.
        ResolvedColor=vec4(FiniteColor(texelFetch(CurrentColor,Pixel,0).rgb),0);
        ResolvedDepth=1.0;
        return;
    }
    bool Reactive=RejectedAt(Pixel);
    ResolvedColor=vec4(Current,Reactive ? 0.0 : 1.0);
    ResolvedDepth=Depth;
    if (settings.JitterAndHistory.z<0.5 || Reactive) return;

    vec4 World=settings.InverseCurrentViewProjection
        *vec4(RasterUV.x*2.0-1.0,1.0-RasterUV.y*2.0,Depth,1.0);
    if (!Finite4(World) || abs(World.w)<0.00000001) return;
    vec4 Previous=settings.PreviousUnjitteredViewProjection*(World/World.w);
    if (!Finite4(Previous) || Previous.w<=0.00001) return;
    vec3 PreviousNdc=Previous.xyz/Previous.w;
    vec2 PreviousUV=vec2(PreviousNdc.x*0.5+0.5,0.5-PreviousNdc.y*0.5);
    vec2 Border=settings.Dimensions.zw*0.5;
    if (any(lessThan(PreviousUV,Border)) || any(greaterThan(PreviousUV,vec2(1)-Border))
        || PreviousNdc.z<0.0 || PreviousNdc.z>=1.0) return;
    ivec2 PreviousPixel=clamp(ivec2(PreviousUV*vec2(Size)),ivec2(0),Size-1);
    float OldDepth=texelFetch(HistoryDepth,PreviousPixel,0).r;
    if (isnan(OldDepth) || isinf(OldDepth) || OldDepth<0.0 || OldDepth>=1.0) return;
    vec2 OldCenter=(vec2(PreviousPixel)+0.5)*settings.Dimensions.zw;
    vec4 OldWorld=settings.InversePreviousUnjitteredViewProjection
        *vec4(OldCenter.x*2.0-1.0,1.0-OldCenter.y*2.0,OldDepth,1.0);
    if (!Finite4(OldWorld) || OldWorld.w<=0.00000001) return;
    // With the supported perspective RH_ZO camera, clip W is positive view
    // distance. Compare in that space rather than using nonlinear depth deltas.
    float OldDistance=1.0/OldWorld.w;
    if (abs(OldDistance-Previous.w)>max(0.01,Previous.w*0.005)) return;
    vec4 History=texture(HistoryColor,PreviousUV);
    // Alpha is eligibility, not scene transparency. Reject mixed unsupported
    // history footprints rather than interpolating stale masked pixels.
    if (!Finite4(History) || History.a<0.999) return;

    vec3 Low=vec3(1e30),High=vec3(-1e30),Mean=vec3(0),Moment=vec3(0);
    for (int Y=-1;Y<=1;++Y) for (int X=-1;X<=1;++X) {
        vec3 Color=ToYCoCg(FiniteColor(texelFetch(CurrentColor,
            clamp(RasterPixel+ivec2(X,Y),ivec2(0),Size-1),0).rgb));
        Low=min(Low,Color);High=max(High,Color);Mean+=Color;Moment+=Color*Color;
    }
    Mean/=9.0;
    vec3 Deviation=sqrt(max(Moment/9.0-Mean*Mean,vec3(0)));
    Low=max(Low,Mean-Deviation*1.25);High=min(High,Mean+Deviation*1.25);
    vec3 Clipped=FiniteColor(FromYCoCg(ClipHistory(ToYCoCg(History.rgb),Low,High)));
    float CurrentLuma=dot(Current,vec3(0.2126,0.7152,0.0722));
    float OldLuma=dot(Clipped,vec3(0.2126,0.7152,0.0722));
    // A high-contrast pixel legitimately changes with its subpixel coverage.
    // Only luminance change outside local variance should force a fresh sample;
    // treating every black/white phase as a lighting discontinuity prevents TAA.
    float UnexplainedChange=max(abs(CurrentLuma-OldLuma)-3.0*Deviation.x,0.0);
    float Change=UnexplainedChange/max(max(CurrentLuma,OldLuma),0.05);
    float Motion=length((UV-PreviousUV)*settings.Dimensions.xy);
    float Weight=settings.JitterAndHistory.w*exp(-0.06*Motion)*(1.0-clamp(Change*2.0,0.0,1.0));
    ResolvedColor.rgb=FiniteColor(mix(Current,Clipped,Weight));
}
