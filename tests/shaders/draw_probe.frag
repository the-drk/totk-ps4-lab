#version 450
layout(push_constant) uniform DrawState { vec4 color; float depth; } draw;
layout(std140, set = 0, binding = 0) uniform Snapshot { uvec4 data; } snapshot;
layout(location = 0) out vec4 pixel;
void main() {
    uint shift = snapshot.data.x;
    if (shift == 0) {
        pixel = draw.color;
    } else {
        uvec3 channels = uvec3(draw.color.rgb);
        uint pattern = channels.r + 2u * channels.g + 4u * channels.b;
        pattern = 1u + (pattern - 1u + shift) % 7u;
        pixel = vec4(float(pattern & 1u), float((pattern >> 1u) & 1u),
                     float((pattern >> 2u) & 1u), float(128u + shift) / 255.0);
    }
}
