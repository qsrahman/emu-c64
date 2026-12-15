#include <metal_stdlib>
using namespace metal;

// Keep in step with DisplayUniforms in DisplayRenderer.swift.
struct Uniforms {
    float2 origin;   // top left of the shown part, in texels
    float2 size;     // its size, in texels
    float2 texture;  // the texture's size
    float effect;    // 0 none, 1 scanlines, 2 CRT
    float strength;  // 0.2 to 1: how strong the effect is
};

struct Vertex {
    float4 position [[position]];
    float2 texel;
};

vertex Vertex displayVertex(uint id [[vertex_id]], constant Uniforms &uniforms [[buffer(0)]]) {
    // A rectangle filling the viewport, as a four-vertex strip.
    const float2 corner = float2(id & 1, id >> 1);
    Vertex out;
    out.position = float4(corner.x * 2 - 1, 1 - corner.y * 2, 0, 1);
    out.texel = uniforms.origin + corner * uniforms.size;
    return out;
}

fragment float4 displayFragment(Vertex in [[stage_in]], texture2d<float> frame [[texture(0)]],
                                sampler frameSampler [[sampler(0)]],
                                constant Uniforms &uniforms [[buffer(0)]]) {
    float4 color = frame.sample(frameSampler, in.texel / uniforms.texture);
    if (uniforms.effect < 0.5) {
        return color;
    }
    const float strength = uniforms.strength;
    // Darken toward the edges of each emulated line. The picture loses about 15% of its light on
    // average at full strength; the factors below give it back, so the effect changes the look and
    // not the brightness.
    const float distance = abs(fract(in.texel.y) - 0.5) * 2;
    color.rgb *= 1 - 0.45 * strength * distance * distance;
    float gain = 1 / (1 - 0.15 * strength);
    if (uniforms.effect > 1.5) {
        // A phosphor mask: every third screen pixel favors one of red, green and blue.
        const uint column = uint(in.position.x) % 3;
        const float3 mask = mix(float3(1 - 0.3 * strength), float3(1.0),
                                float3(column == 0, column == 1, column == 2));
        color.rgb *= mask;
        gain /= 1 - 0.2 * strength;
        // Corners are dimmer than the middle, as on a curved tube.
        const float2 edge = (in.texel - uniforms.origin) / uniforms.size;
        const float2 inside = edge * (1 - edge);
        color.rgb *= pow(saturate(16 * inside.x * inside.y), 0.2 * strength);
    }
    color.rgb *= gain;
    return saturate(color);
}
