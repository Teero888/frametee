#version 450
// Pixels with straight edges at any size: only where a dot of the viewport
// covers two of them are they mixed.
layout(binding = 0) uniform Draw {
  vec4 rect;
  vec4 from;
  vec4 tint;
  vec4 light;
  float layer;
} draw;
layout(binding = 1) uniform sampler2DArray pictures;
layout(location = 0) in vec2 pixel;
layout(location = 0) out vec4 color;
void main() {
  vec2 size = vec2(textureSize(pictures, 0).xy);
  vec2 edge = floor(pixel + 0.5);
  vec2 at = edge + clamp((pixel - edge) / max(fwidth(pixel), vec2(1e-5)), -0.5, 0.5);
  vec4 c = texture(pictures, vec3(at / size, draw.layer));
  color = vec4(mix(c.rgb, draw.light.rgb, draw.light.a), c.a) * draw.tint;
}
