struct FrameConstants {
    float4 clipX;
    float4 clipY;
    float4 clipZ;
    float4 clipOrigin;
    float4 eyeDaylight;
    float4 horizonFogNear;
    float4 fogFarMode;
};

[[vk::push_constant]]
ConstantBuffer<FrameConstants> frame;

[[vk::binding(0, 0)]]
Texture2D<float4> atlas;

[[vk::binding(1, 0)]]
SamplerState atlasSampler;

struct WorldVertex {
    [[vk::location(0)]] float3 position : POSITION;
    [[vk::location(1)]] float2 uv : TEXCOORD0;
    [[vk::location(2)]] float4 tint : TEXCOORD1;
};

struct ScreenVertex {
    float4 position : SV_Position;
    [[vk::location(0)]] float2 uv : TEXCOORD0;
    [[vk::location(1)]] float4 tint : TEXCOORD1;
    [[vk::location(2)]] float distanceToEye : TEXCOORD2;
};

ScreenVertex vertexMain(WorldVertex input)
{
    float3 relative = input.position - frame.eyeDaylight.xyz;
    ScreenVertex output;
    output.position = frame.clipX * relative.x + frame.clipY * relative.y + frame.clipZ * relative.z + frame.clipOrigin;
    output.uv = input.uv;
    output.tint = input.tint;
    output.distanceToEye = length(relative);
    return output;
}

float3 shiftHue(float3 color, float shift)
{
    float high = max(color.r, max(color.g, color.b));
    float low = min(color.r, min(color.g, color.b));
    float range = high - low;
    if (range < 0.00001 || shift == 0.0)
        return color;
    float sector = high == color.r ? (color.g - color.b) / range :
        high == color.g ? 2.0 + (color.b - color.r) / range : 4.0 + (color.r - color.g) / range;
    float hue = frac(sector / 6.0 + shift);
    float3 base = saturate(abs(frac(hue + float3(0.0, 2.0 / 3.0, 1.0 / 3.0)) * 6.0 - 3.0) - 1.0);
    return low + range * base;
}

float4 fragmentMain(ScreenVertex input) : SV_Target0
{
    uint mode = (uint)frame.fogFarMode.y;
    if (mode == 5)
        return input.tint;

    float4 texel = atlas.Sample(atlasSampler, input.uv);
    if (mode == 6) {
        float alpha = texel.a * input.tint.a;
        clip(alpha - 0.003);
        return float4(input.tint.rgb * (0.75 + 0.25 * texel.rgb), alpha);
    }
    if (mode == 7) {
        float2 local = 2.0 * input.uv - 1.0;
        float2 curl = local - float2(0.28, 0.17);
        float radius = dot(local, local);
        float density = 0.78 * exp(-3.7 * radius) + 0.22 * exp(-7.0 * dot(curl, curl));
        float alpha = input.tint.a * density * (1.0 - smoothstep(0.42, 1.0, radius));
        clip(alpha - 0.003);
        return float4(input.tint.rgb, alpha);
    }
    if (mode == 9 || mode == 10) {
        float2 local = 2.0 * input.uv - 1.0;
        float radius = dot(local, local);
        float edge = saturate(1.0 - radius);
        float alpha = input.tint.a * (mode == 9 ? 1.0 - smoothstep(0.42, 1.0, radius) : edge * edge);
        float3 color = lerp(float3(0.33, 0.025, 0.045), float3(0.58, 0.065, 0.075), 1.0 - input.uv.y);
        clip(alpha - 0.012);
        return float4(input.tint.rgb * color, alpha);
    }

    float alpha = texel.a * input.tint.a;
    if (mode == 11) {
        clip(texel.a - 0.45);
        return float4(texel.rgb * input.tint.rgb, 1.0);
    }
    if (mode == 12) {
        clip(texel.a - 0.5);
        float fog = frame.fogFarMode.x > frame.horizonFogNear.w
            ? smoothstep(frame.horizonFogNear.w, frame.fogFarMode.x, input.distanceToEye) : 0.0;
        float3 colour = shiftHue(texel.rgb, frame.fogFarMode.z) * input.tint.rgb;
        return float4(lerp(colour, frame.horizonFogNear.rgb, fog), 1.0);
    }
    if (mode == 3) {
        clip(alpha - 0.003);
        return float4(texel.rgb * input.tint.rgb, alpha);
    }
    if (mode == 4 || mode == 8) {
        if (mode == 8)
            clip(alpha - 0.012);
        return float4(texel.rgb * input.tint.rgb, alpha);
    }
    if (mode == 1)
        clip(alpha - 0.5);
    if (mode == 2)
        clip(alpha - 0.001);

    float lighting = 0.30 + 0.70 * frame.eyeDaylight.w;
    float fog = frame.fogFarMode.x > frame.horizonFogNear.w
        ? smoothstep(frame.horizonFogNear.w, frame.fogFarMode.x, input.distanceToEye) : 0.0;
    float3 colour = lerp(texel.rgb * input.tint.rgb * lighting, frame.horizonFogNear.rgb, fog);
    return float4(colour, mode == 2 ? alpha : 1.0);
}
