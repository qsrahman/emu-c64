#include <metal_stdlib>
using namespace metal;

// Keep in step with DisplayUniforms in DisplayRenderer.swift.
struct Uniforms {
    float2 origin;   // top left of the shown part, in texels
    float2 size;     // its size, in texels
    float2 texture;  // the texture's size
    float scanlines; // 0 or 1
    float padding;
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
    // Darken toward the edges of each emulated line.
    const float distance = abs(fract(in.texel.y) - 0.5) * 2;
    color.rgb *= 1 - uniforms.scanlines * 0.45 * distance * distance;
    return color;
}
