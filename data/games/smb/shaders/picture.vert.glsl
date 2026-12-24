#version 450
// A rectangle of a texture's layer, somewhere in the viewport.
layout(binding = 0) uniform Draw {
  vec4 rect;  // on the screen: left, top, right, bottom, from -1 to 1
  vec4 from;  // in the texture, in pixels: the same
  vec4 tint;
  vec4 light; // mixed toward this color by its alpha
  float layer;
} draw;
layout(location = 0) in vec2 corner;
layout(location = 0) out vec2 pixel;
void main() {
  gl_Position = vec4(mix(draw.rect.xy, draw.rect.zw, corner), 0.0, 1.0);
  pixel = mix(draw.from.xy, draw.from.zw, corner);
}
