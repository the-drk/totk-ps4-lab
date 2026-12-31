#version 450
layout(push_constant) uniform DrawState { vec4 color; float depth; } draw;
layout(location = 0) out vec4 pixel;
void main() {
    pixel = draw.color;
}
