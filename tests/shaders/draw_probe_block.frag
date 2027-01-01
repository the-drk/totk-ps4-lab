#version 450
// One fragment emits one complete little-endian 4x4 block. The BC1
// attachment stores only xy. BC3 uses xy for alpha and zw for color.
layout(push_constant) uniform DrawState { uint bytes; } draw;
layout(location = 0) out uvec4 block;
void main() {
    // Selector zero everywhere, red RGB565 endpoint and half alpha for BC3.
    block = draw.bytes == 8u ? uvec4(0xf800u, 0u, 0u, 0u)
                             : uvec4(128u, 0u, 0xf800u, 0u);
}
